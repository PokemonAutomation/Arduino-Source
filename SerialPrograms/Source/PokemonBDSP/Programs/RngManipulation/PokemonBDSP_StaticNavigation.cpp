/*  BDSP Static Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "CommonTools/VisualDetector.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP_StaticNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


bool walk_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const StaticEncounter& encounter, std::string& failure
){
    //  The dialogue box takes two B presses to close, and the first may not have been made yet.
    //  Press B until it is gone.
    if (!close_overworld_dialog(env.console, context)){
        failure = "the dialogue box would not close";
        return false;
    }

    if (!walk_to_next_area(env.console, context, {0, +1}, encounter.entrance_fade)){
        failure = "could not enter the " + STRING_POKEMON + "'s area";
        return false;
    }

    for (const StaticEncounterStep& step : encounter.walk_to_pokemon){
        pbf_press_dpad(context, step.direction, step.hold, step.release);
    }
    context.wait_for_all_requests();
    return true;
}


bool step_up_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock deadline, std::string& failure
){
    context.wait_for_all_requests();
    //  The last B press closes the menu.
    //  Hold up over it so the step starts right away, with no idle animation in between to add rolls.
    //  Up is held long enough to turn and take two steps, since the walk in stops a space short.
    //  Walking on into the encounter is harmless, since it starts once the player reaches it.
    ssf_press_dpad(context, DPAD_UP, 200ms, 800ms, 0ms);
    ssf_press_button(context, BUTTON_B, 0ms, 80ms, 0ms);
    //  Presses are only sent once something comes after them, so wait out the rest of the hold.
    pbf_wait(context, 600ms);

    //  Wait for the menu's dialogue box to close first, so it is not taken for the Pokemon's.
    DetectorToFinder<ShortDialogDetector> closed(
        "ShortDialogClosed", DetectorToFinder<ShortDialogDetector>::FinderType::GONE, 100ms
    );
    if (wait_until(env.console, context, deadline, {{closed}}) < 0){
        failure = "the menu's dialogue box did not close after stepping up";
        return false;
    }

    //  The Pokemon's dialogue box needs one A press before the one that starts the battle.
    //  Leave a second between them, so the second is not lost.
    ShortDialogWatcher dialog;
    if (wait_until(env.console, context, deadline, {{dialog}}) < 0){
        failure = "the " + STRING_POKEMON + "'s dialogue box did not come up in time after stepping up";
        return false;
    }
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    env.log_info("Stepped up to the " + STRING_POKEMON + ".", COLOR_BLUE);
    return true;
}


}
}
}
