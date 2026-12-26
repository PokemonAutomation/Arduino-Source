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
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/Language.h"
#include "PokemonChampions_BattleFormatReader.h"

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
//  Same slugs as `BattleEvent::value`, e.g. "bad-poison". Empty for `NONE`.
const std::string& status_condition_slug(StatusCondition status);


struct BattlePokemon{
    //  Form slug, e.g. "rotom-heat" or "charizard-mega-x". Empty if no sprite matches well enough,
    //  or if more than one does. Then `candidates` has these.
    std::string slug;
    std::vector<std::string> candidates;

    StatusCondition status = StatusCondition::NONE;

    //  How much HP is left, from 0 to 1.
    double hp_ratio = 0;

    //  The numbers under the HP bar. -1 if they can't be read.
    //  The game only shows a percentage for the opponent. So `max_hp` is always 100 for them.
    int hp = -1;
    int max_hp = -1;

    //  You are choosing what this Pokemon does.
    bool selecting = false;

    //  One line for the logs, e.g. "garchomp-mega: 120/183 (66%), burn".
    std::string to_str() const;
};


ImageFloatBox battle_plate_box(BattleSlot slot);

//  Is the plate of this Pokemon on the screen?
bool detect_battle_plate(const ImageViewRGB32& screen, BattleSlot slot);

//  Returns nothing if the plate isn't on the screen.
std::optional<BattlePokemon> read_battle_pokemon(
    Logger& logger,
    const ImageViewRGB32& screen, BattleSlot slot
);

//  Only read how much of the HP bar is left, from 0 to 1. This is fast enough for every frame.
//  Returns nothing if the plate isn't on the screen.
std::optional<double> read_battle_hp_ratio(const ImageViewRGB32& screen, BattleSlot slot);

//  Read the name on the plate. It is the nickname if the Pokemon has one, so it can be in any language.
//  Only call this if the plate is on the screen.
std::string read_battle_pokemon_name(
    Logger& logger, Language language,
    const ImageViewRGB32& screen, BattleSlot slot
);


struct BattleHud{
    std::array<std::optional<BattlePokemon>, 4> pokemon;

    const std::optional<BattlePokemon>& operator[](BattleSlot slot) const{ return pokemon[(size_t)slot]; }
    std::optional<BattlePokemon>& operator[](BattleSlot slot){ return pokemon[(size_t)slot]; }

    //  Nothing is on the screen.
    bool empty() const;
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
