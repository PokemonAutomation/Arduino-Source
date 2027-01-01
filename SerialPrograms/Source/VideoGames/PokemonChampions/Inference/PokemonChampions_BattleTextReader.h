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
#include <optional>
#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/Language.h"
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


void add_tests_BattleTextReader(UnitTestDatabase& database);


}
}
}
#endif
