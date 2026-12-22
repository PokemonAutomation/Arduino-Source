/*  BDSP Static Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/PrettyPrint.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP_StaticNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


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

    ScreenFade fade = encounter.entrance_fade;
    if (!walk_until_faded(env.console, context, {0, +1}, fade)){
        failure = "the screen never faded at the entrance";
        return false;
    }
    WallClock faded_time = current_time();
    double faded_seconds = wait_until_shown(env.console, context, faded_time, fade);
    if (faded_seconds < 0){
        failure = "the screen stayed faded at the entrance";
        return false;
    }
    env.log("The " + STRING_POKEMON + "'s area showed " + tostr_default(faded_seconds) + "s after the screen faded.");

    for (const StaticEncounterStep& step : encounter.walk_to_pokemon){
        pbf_press_dpad(context, step.direction, step.hold, step.release);
    }
    context.wait_for_all_requests();
    return true;
}



}
}
}
