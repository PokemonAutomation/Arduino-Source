/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the battle message at the bottom of the screen, e.g. "It's super effective!".
 *  See `BattleTextParser` for what the messages are turned into.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleTextReader_H
#define PokemonAutomation_PokemonChampions_BattleTextReader_H

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/Language.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{

class Logger;
class ImageRGB32;
class ImageViewRGB32;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  For the OCR: turn white text into black text on white, without what is behind the text.
//  This keeps the edges of the letters smooth. They are thin, so black and white isn't enough.
ImageRGB32 white_text_to_black(const ImageViewRGB32& image, bool allow_yellow = false);

//  Is it the same text on two frames? `lines` is where the text is on each one.
bool is_same_battle_text(
    const PackedBinaryMatrix& matrix, const std::vector<ImagePixelBox>& lines,
    const PackedBinaryMatrix& last_matrix, const std::vector<ImagePixelBox>& last_lines
);

ImageFloatBox battle_text_box();

//  Read the message that is on the screen.
//  Returns nothing if there is no text, or if it isn't a battle message.
//  `format`: see `BattleTextParser::parse()`.
std::optional<BattleEvent> read_battle_text(
    Logger& logger, Language language,
    const ImageViewRGB32& screen,
    BattleFormat format = BattleFormat::UNKNOWN
);


//  Read each battle message once, in order. This never stops the inference session.
//
//  `on_event` is called from the thread that runs the inference, right after the message is read.
class BattleTextWatcher : public VisualInferenceCallback{
public:
    using EventCallback = std::function<void(const BattleEvent& event, WallClock timestamp)>;

    BattleTextWatcher(Logger& logger, Language language, BattleFormat format, EventCallback on_event);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

private:
    Logger& m_logger;
    const Language m_language;
    const BattleFormat m_format;
    const EventCallback m_on_event;

    //  The text on the last frame. `m_last_lines` is empty if there was none.
    PackedBinaryMatrix m_last_matrix;
    std::vector<ImagePixelBox> m_last_lines;
    //  How many times the text on the last frame has been read. It is `MAX_ATTEMPTS` once that worked.
    size_t m_attempts = 0;
    WallClock m_last_attempt = WallClock();

    //  The last message, until there is no text for a while.
    std::string m_last_event;
    WallClock m_last_seen = WallClock();
};


void add_tests_BattleTextReader(UnitTestDatabase& database);


}
}
}
#endif
