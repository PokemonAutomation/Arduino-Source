/*  Battle HUD Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Find the plates of the Pokemon in battle. They have the sprite, the HP and the status condition.
 *
 *  Your plates are at the bottom left, and the opponent's are at the top right. In doubles, there
 *  are two on each side. The game hides them during most animations.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleHudReader_H
#define PokemonAutomation_PokemonChampions_BattleHudReader_H

#include <array>
#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "PokemonChampions_BattleFormatReader.h"

namespace PokemonAutomation{

class ImageViewRGB32;
class UnitTestDatabase;
class VideoOverlaySet;

namespace NintendoSwitch{
namespace PokemonChampions{


//  The plates, as they are on the screen. Singles only uses `OWN_LEFT` and `OPPONENT_RIGHT`.
enum class BattleSlot{
    OWN_LEFT,
    OWN_RIGHT,
    OPPONENT_LEFT,
    OPPONENT_RIGHT,
};
constexpr std::array<BattleSlot, 4> ALL_BATTLE_SLOTS{
    BattleSlot::OWN_LEFT,
    BattleSlot::OWN_RIGHT,
    BattleSlot::OPPONENT_LEFT,
    BattleSlot::OPPONENT_RIGHT,
};
constexpr bool is_own_slot(BattleSlot slot){
    return slot == BattleSlot::OWN_LEFT || slot == BattleSlot::OWN_RIGHT;
}
//  Always true if the format is unknown.
bool is_slot_used(BattleSlot slot, BattleFormat format);
const std::string& battle_slot_name(BattleSlot slot);


ImageFloatBox battle_plate_box(BattleSlot slot);

//  Is the plate of this Pokemon on the screen?
bool detect_battle_plate(const ImageViewRGB32& screen, BattleSlot slot);

//  Is it your turn to choose what a Pokemon does? This looks for the lime ring on its plate, which is there
//  even while the menu is still moving in.
bool detect_battle_menu(const ImageViewRGB32& screen);

void make_battle_hud_overlays(VideoOverlaySet& items, BattleFormat format = BattleFormat::UNKNOWN);


void add_tests_BattleHudReader(UnitTestDatabase& database);


}
}
}
#endif
