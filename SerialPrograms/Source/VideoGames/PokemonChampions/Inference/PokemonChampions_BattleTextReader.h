/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the battle message at the bottom of the screen, e.g. "It's super effective!", and the popups that
 *  show an Ability or an item when it does something, e.g. "Garchomp's Rough Skin".
 *  See `BattleTextParser` for what they are turned into.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleTextReader_H
#define PokemonAutomation_PokemonChampions_BattleTextReader_H

#include <array>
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
//  `min_level`: this and below is the background. `max_level`: this and above is the inside of a letter.
ImageRGB32 white_text_to_black(
    const ImageViewRGB32& image, bool allow_yellow = false,
    int min_level = 110, int max_level = 210
);

//  Text is on the screen for many frames. This tells when to read it: once it stops changing, and then a
//  few more times if it couldn't be read, since something may have been in front of it.
class BattleTextStabilizer{
public:
    //  Call this for every frame. `lines` is where the text is, and it is empty if there is none.
    //  Returns true if the text has to be read now.
    bool process_text(
        const PackedBinaryMatrix& matrix, const std::vector<ImagePixelBox>& lines,
        WallClock timestamp, std::chrono::milliseconds retry_delay
    );

    //  This text won't be read again, even if it can't be read this time.
    bool is_last_attempt() const;

    //  The text was read. So don't read it again until it changes.
    void set_read();

    //  Is it another message than the last one? A message can come back if it wasn't detected for a
    //  moment, or if it changed enough to look like another text. Then it is still the same one.
    bool is_new_message(std::string message);

private:
    //  The text on the last frame. `m_last_lines` is empty if there was none.
    PackedBinaryMatrix m_last_matrix;
    std::vector<ImagePixelBox> m_last_lines;
    //  How many times the text on the last frame has been read. It is the maximum once that worked.
    size_t m_attempts = 0;
    WallClock m_last_attempt = WallClock();

    //  The last message, until there is no text for a while.
    std::string m_last_message;
    WallClock m_last_seen = WallClock();
};


//  Read the message that is on the screen.
//  Returns nothing if there is no text, or if it isn't a battle message.
std::optional<BattleEvent> read_battle_text(
    Logger& logger, Language language,
    const ImageViewRGB32& screen
);


//  Your popups are on the left edge of the screen, and the opponent's are on the right edge. There can be
//  two on each side.
enum class BattlePopupSlot{
    OWN_TOP,
    OWN_BOTTOM,
    OPPONENT_TOP,
    OPPONENT_BOTTOM,
};
constexpr std::array<BattlePopupSlot, 4> ALL_BATTLE_POPUP_SLOTS{
    BattlePopupSlot::OWN_TOP,
    BattlePopupSlot::OWN_BOTTOM,
    BattlePopupSlot::OPPONENT_TOP,
    BattlePopupSlot::OPPONENT_BOTTOM,
};

//  Returns nothing if there is no popup there. See `BattleTextParser::parse_popup()`.
std::optional<BattleEvent> read_battle_popup(
    Logger& logger, Language language,
    const ImageViewRGB32& screen, BattlePopupSlot slot
);


//  Read each battle message and each popup once, in order. This never stops the inference session.
//
//  `on_event` is called from the thread that runs the inference, right after the text is read.
class BattleTextWatcher : public VisualInferenceCallback{
public:
    using EventCallback = std::function<void(const BattleEvent& event, WallClock timestamp)>;

    BattleTextWatcher(Logger& logger, Language language, EventCallback on_event);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

private:
    Logger& m_logger;
    const Language m_language;
    const EventCallback m_on_event;

    BattleTextStabilizer m_message_stabilizer;
    std::array<BattleTextStabilizer, ALL_BATTLE_POPUP_SLOTS.size()> m_popup_stabilizers;
};


void add_tests_BattleTextReader(UnitTestDatabase& database);


}
}
}
#endif
