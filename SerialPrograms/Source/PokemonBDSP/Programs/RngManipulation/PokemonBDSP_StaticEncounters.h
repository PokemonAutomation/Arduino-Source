/*  BDSP Static Encounters
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StaticEncounters_H
#define PokemonAutomation_PokemonBDSP_StaticEncounters_H

#include <stdint.h>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  One d-pad press.
struct StaticEncounterStep{
    DpadPosition direction;
    Milliseconds hold;
    Milliseconds release;
};

//  How the encounter is started from where the blinks are watched.
enum class StaticInteraction{
    //  Press A to talk to the Pokemon.
    //  The player's eye can still be watched afterward, and its blinks show the rolls the talk added.
    Talk,
    //  Step up to the Pokemon.
    //  The player's eye can't be seen afterward, so the press is timed from the blinks before the step.
    //  A dialogue box comes up, which takes one A press before the one that starts the battle.
    StepUp,
};

//  What Static RNG and Roaming Legendary RNG need to know about where one target is met.
//  Each target the programs support has an entry in the table in the .cpp file.
//  The eye boxes are fixed, so nobody has to draw them while an attempt is running.
//  They are for a 16:9 picture of the whole screen.
struct StaticEncounter{
    const char* target_slug;    //  the slug in the RNG target table

    //  The characters that blink next to the Pokemon: humanoids, the player included,
    //  and Pokemon, the target included.
    uint8_t humanoids;
    uint8_t pokemon;

    //  How alike the player's eye must look from one check to the next to be holding still outside.
    //  Lower when something moves near the eye.
    double outside_eye_steadiness;

    //  The color the screen fades to on entering the Pokemon's area.
    ScreenFade entrance_fade;
    //  From where the map changes, to where the blinks are watched near the Pokemon.
    std::vector<StaticEncounterStep> walk_to_pokemon;

    //  The player's eye near the Pokemon, with the registered item's dialogue box up.
    ImageFloatBox beside_eye_box;
    //  How alike the player's eye must look from one check to the next to be holding still.
    //  Lower when something moves near the eye.
    double eye_steadiness;

    StaticInteraction interaction;
    //  How long before the press to start the interaction.
    double interact_ahead_seconds;

    //  The rest of the interaction values are for Talk only.

    //  Set if the camera moves to the Pokemon when interacting, so the player's eye can't be seen.
    //  The Pokemon's own eye is watched in "interacting_search_box" instead,
    //  and "interacting_eye_box" is not used.
    bool watch_pokemon_eye;

    //  The player's eye after interacting with the Pokemon.
    //  The camera zooms in when interacting, so the eye moves and grows.
    ImageFloatBox interacting_eye_box;
    //  A larger box around it that the eye is found and followed in, since it sways more when zoomed.
    ImageFloatBox interacting_search_box;

    //  The rolls closing the menu and interacting add, such as by an idle animation while the camera zooms in.
    //  Until the blinks settle it, each count from the least to the most is as likely,
    //  or none at all with "interact_none_chance", for when no idle animation plays.
    uint32_t interact_least_rolls;
    uint32_t interact_most_rolls;
    double interact_none_chance;

    //  Advances from the timed A press to the Pokemon being made.
    uint64_t start_advances;
    //  Before those, the overworld keeps rolling for about this long after the press is sent,
    //  give or take the spread.
    double battle_gap_seconds;
    double battle_gap_spread_seconds;
};

//  The encounter for a target, or nullptr if it is not in the table.
const StaticEncounter* static_encounter(const std::string& target_slug);


}
}
}
#endif
