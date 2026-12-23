/*  Battle Popup Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the popups that show an Ability or an item when it does something, e.g. "Garchomp's Rough Skin".
 *
 *  Yours are on the left edge of the screen, and the opponent's are on the right edge. There can be
 *  two on each side.
 */

#ifndef PokemonAutomation_PokemonChampions_BattlePopupReader_H
#define PokemonAutomation_PokemonChampions_BattlePopupReader_H

#include <array>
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
class ImageViewRGB32;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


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
constexpr BattleSide battle_popup_side(BattlePopupSlot slot){
    return slot == BattlePopupSlot::OWN_TOP || slot == BattlePopupSlot::OWN_BOTTOM
        ? BattleSide::OWN
        : BattleSide::OPPONENT;
}

//  The text of the popup, without the icon next to it.
ImageFloatBox battle_popup_box(BattlePopupSlot slot);

//  Returns nothing if there is no popup there. See `BattleTextParser::parse_popup()`.
std::optional<BattleEvent> read_battle_popup(
    Logger& logger, Language language,
    const ImageViewRGB32& screen, BattlePopupSlot slot
);


//  Read each popup once. This never stops the inference session.
//
//  `on_event` is called from the thread that runs the inference, right after the popup is read.
class BattlePopupWatcher : public VisualInferenceCallback{
public:
    using EventCallback = std::function<void(const BattleEvent& event, WallClock timestamp)>;

    BattlePopupWatcher(Logger& logger, Language language, EventCallback on_event);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

private:
    struct Popup{
        //  The text on the last frame. `lines` is empty if there was none.
        PackedBinaryMatrix matrix;
        std::vector<ImagePixelBox> lines;
        //  How many times this text has been read. It is `MAX_ATTEMPTS` once that worked.
        size_t attempts = 0;
        WallClock last_attempt = WallClock();

        //  The last thing it said, until there is no popup for a while.
        std::string last_event;
        WallClock last_seen = WallClock();
    };

    void process_popup(const ImageViewRGB32& frame, WallClock timestamp, BattlePopupSlot slot);

private:
    Logger& m_logger;
    const Language m_language;
    const EventCallback m_on_event;

    std::array<Popup, ALL_BATTLE_POPUP_SLOTS.size()> m_popups;
};


void add_tests_BattlePopupReader(UnitTestDatabase& database);


}
}
}
#endif
