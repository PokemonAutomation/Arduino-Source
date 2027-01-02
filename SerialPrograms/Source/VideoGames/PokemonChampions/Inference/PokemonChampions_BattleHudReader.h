/*  Battle HUD Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the plates of the Pokemon in battle: which Pokemon it is, its HP and its status condition.
 *
 *  Your plates are at the bottom left, and the opponent's are at the top right. In doubles, there
 *  are two on each side. The game hides them during most animations.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleHudReader_H
#define PokemonAutomation_PokemonChampions_BattleHudReader_H

#include <array>
#include <optional>
#include <string>
#include <vector>
#include "Common/Cpp/EnumStringMap.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "PokemonChampions_BattleFormatReader.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{

class Logger;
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
constexpr BattleSide battle_slot_side(BattleSlot slot){
    return is_own_slot(slot) ? BattleSide::OWN : BattleSide::OPPONENT;
}
//  Always true if the format is unknown.
bool is_slot_used(BattleSlot slot, BattleFormat format);
const std::string& battle_slot_name(BattleSlot slot);


enum class StatusCondition{
    NONE,
    PARALYSIS,
    FREEZE,
    BURN,
    POISON,
    BAD_POISON,
    SLEEP,
    FAINTED,
};
//  Also the names of the icons in StatusIcons.json, e.g. "bad-poison". Empty for `NONE`.
const EnumStringMap<StatusCondition>& STATUS_CONDITION_SLUGS();


struct BattleHp{
    int current = 0;
    int max = 0;
};

struct BattlePokemon{
    //  Form slug, e.g. "rotom-heat" or "charizard-mega-x". Empty if no sprite matches well enough,
    //  or if more than one does. Then `candidates` has these.
    std::string slug;
    std::vector<std::string> candidates;

    StatusCondition status = StatusCondition::NONE;

    //  How much HP is left, from 0 to 1.
    double hp_ratio = 0;

    //  The numbers under the HP bar. Empty if they can't be read.
    //  The game only shows a percentage for the opponent. So `max` is always 100 for them.
    std::optional<BattleHp> hp;

    //  One line for the logs, e.g. "garchomp-mega: 120/183 (66%), burn".
    std::string to_str() const;
};


ImageFloatBox battle_plate_box(BattleSlot slot);

//  Is the plate of this Pokemon on the screen?
bool detect_battle_plate(const ImageViewRGB32& screen, BattleSlot slot);

//  Is it your turn to choose what a Pokemon does? This looks for the lime ring on its plate, which is there
//  even while the menu is still moving in.
bool detect_battle_menu(const ImageViewRGB32& screen);

//  Returns nothing if the plate isn't on the screen.
std::optional<BattlePokemon> read_battle_pokemon(
    Logger& logger,
    const ImageViewRGB32& screen, BattleSlot slot
);

//  Only read how much of the HP bar is left, from 0 to 1. This is fast enough for every frame.
//  Returns nothing if the plate isn't on the screen.
std::optional<double> read_battle_hp_ratio(const ImageViewRGB32& screen, BattleSlot slot);


struct BattleHud{
    std::array<std::optional<BattlePokemon>, 4> pokemon;

    const std::optional<BattlePokemon>& operator[](BattleSlot slot) const{ return pokemon[(size_t)slot]; }
    std::optional<BattlePokemon>& operator[](BattleSlot slot){ return pokemon[(size_t)slot]; }
};

//  Read all the plates on the screen. Give the format if you know it, so that this only looks at the
//  plates that it uses.
BattleHud read_battle_hud(
    Logger& logger,
    const ImageViewRGB32& screen,
    BattleFormat format = BattleFormat::UNKNOWN
);

void make_battle_hud_overlays(VideoOverlaySet& items, BattleFormat format = BattleFormat::UNKNOWN);


void add_tests_BattleHudReader(UnitTestDatabase& database);


}
}
}
#endif
