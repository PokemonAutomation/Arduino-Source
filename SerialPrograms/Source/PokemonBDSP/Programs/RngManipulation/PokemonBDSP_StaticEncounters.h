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
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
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

//  Where the state is found at the start of an attempt.
enum class StaticRecoveryPlace{
    //  Outside the Pokemon's area, where the game was saved.
    Outside,
    //  In the player's secret base.
    //  The game was saved in the Grand Underground, below the base's entrance,
    //  and going up from there leads to just outside the Pokemon's area.
    SecretBase,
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
    //  Turn up to the Pokemon and press A to talk to it, and that press is the timed one.
    //  It is timed from the blinks before closing the menu.
    TimedTalk,
    //  Run up to the Pokemon from far away, which brings up its dialogue box.
    //  The Pokemon's own blinks then show the rolls added on the way.
    RunUp,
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

    StaticRecoveryPlace recovery_place;

    //  How alike the player's eye must look from one check to the next to be holding still outside.
    //  Lower when something moves near the eye. Not used for the secret base.
    double outside_eye_steadiness = 0.85;

    //  The color the screen fades to on entering the Pokemon's area.
    ScreenFade entrance_fade = ScreenFade::Black;
    //  Set if the Pokemon is summoned with the Azure Flute instead of entering its area.
    //  "entrance_fade" is not used then.
    bool azure_flute = false;
    //  From where the map changes, or the Azure Flute's cutscene ends,
    //  to where the blinks are watched near the Pokemon.
    std::vector<StaticEncounterStep> walk_to_pokemon;

    //  The player's eye near the Pokemon, with the registered item's dialogue box up.
    ImageFloatBox beside_eye_box;
    //  The same as "outside_eye_steadiness", near the Pokemon.
    double eye_steadiness = 0.85;

    StaticInteraction interaction;
    //  How long before the press to start the interaction.
    //  For TimedTalk, how long before the press to stop watching the blinks.
    double interact_ahead_seconds;

    //  The next four values are for Talk and RunUp only.

    //  Set if the player's eye can't be seen after interacting. Always set for RunUp.
    //  The Pokemon's own eye is watched in "interacting_search_box" instead.
    bool watch_pokemon_eye = false;
    //  What the Pokemon's own eye looks like. Only used with "watch_pokemon_eye".
    PokemonEyeLook pokemon_eye{};
    //  The player's eye after interacting, when the camera zooms in. Not used with "watch_pokemon_eye".
    ImageFloatBox interacting_eye_box{0, 0, 0, 0};
    //  A larger box that the eye is found and followed in, since it sways more when zoomed.
    ImageFloatBox interacting_search_box{0, 0, 0, 0};

    //  The rolls the interaction adds: any count from the least to the most,
    //  or none at all with "interact_none_chance".
    //  For Talk and RunUp, later blinks settle the count.
    uint32_t interact_least_rolls = 0;
    uint32_t interact_most_rolls = 0;
    double interact_none_chance = 0;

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
