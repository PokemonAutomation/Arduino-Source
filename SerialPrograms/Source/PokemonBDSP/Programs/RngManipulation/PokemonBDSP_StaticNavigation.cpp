/*  BDSP Static Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "CommonTools/VisualDetector.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP_StaticNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  From one step below where the game asks about the Azure Flute,
//  play it and wait for the cutscene to end.
static bool play_azure_flute(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    //  Held longer than one step takes, which is harmless, since the dialogue box stops the player.
    pbf_press_dpad(context, DPAD_UP, 1000ms, 0ms);
    context.wait_for_all_requests();
    ShortDialogWatcher message;
    if (wait_until(env.console, context, 5s, {{message}}) < 0){
        failure = "the message about the Azure Flute did not come up";
        return false;
    }

    //  An A press while the text is still being written only finishes it, so another may be needed.
    bool asked = false;
    for (size_t c = 0; c < 4 && !asked; c++){
        pbf_press_button(context, BUTTON_A, 160ms, 0ms);
        context.wait_for_all_requests();
        SelectionArrowFinder yes_no(env.console.overlay(), {0.50, 0.55, 0.40, 0.25}, COLOR_YELLOW);
        asked = wait_until(env.console, context, 3s, {{yes_no}}) == 0;
    }
    if (!asked){
        failure = "the question about playing the Azure Flute did not come up";
        return false;
    }

    //  Say yes, then close the dialogue box after it, which starts the cutscene.
    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
    context.wait_for_all_requests();
    ShortDialogWatcher answer;
    if (wait_until(env.console, context, 5s, {{answer}}) < 0){
        failure = "the dialogue box after choosing to play the Azure Flute did not come up";
        return false;
    }
    bool started = false;
    for (size_t c = 0; c < 4 && !started; c++){
        pbf_press_button(context, BUTTON_A, 160ms, 0ms);
        context.wait_for_all_requests();
        DetectorToFinder<ShortDialogDetector> closed(
            "ShortDialogClosed", DetectorToFinder<ShortDialogDetector>::FinderType::GONE, 500ms
        );
        started = wait_until(env.console, context, 3s, {{closed}}) == 0;
    }
    if (!started){
        failure = "the Azure Flute's cutscene did not start";
        return false;
    }
    env.log_info("Playing the Azure Flute.", COLOR_BLUE);

    //  The cutscene takes about 40 s, with a white screen after about 25 s.
    //  Bright parts before that could be taken for a dialogue box, so only look for one after it.
    DetectorToFinder<WhiteScreenDetector> white("WhiteScreenWatcher", 0ms);
    if (wait_until(env.console, context, 40s, {{white, 15ms}}) < 0){
        env.log_warning("The cutscene's white screen was not seen. Looking for the dialogue box anyway.");
    }else{
        wait_until_shown(env.console, context, ScreenFade::White);
    }
    ShortDialogWatcher ended;
    if (wait_until(env.console, context, 40s, {{ended}}) < 0){
        failure = "the dialogue box after the Azure Flute's cutscene did not come up";
        return false;
    }
    if (!close_overworld_dialog(env.console, context)){
        failure = "the dialogue box after the Azure Flute's cutscene would not close";
        return false;
    }
    //  Let the player be controlled again.
    context.wait_for(1000ms);
    return true;
}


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

    if (encounter.azure_flute){
        if (!play_azure_flute(env, context, failure)){
            return false;
        }
    }else if (!walk_to_next_area(env.console, context, {0, +1}, encounter.entrance_fade)){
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


bool run_up_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    context.wait_for_all_requests();
    //  The last B press closes the menu.
    //  Hold up over it so the run starts right away, with no idle animation in between to add rolls.
    //  Wait for the menu's dialogue box to close first, so it is not taken for the Pokemon's.
    DetectorToFinder<ShortDialogDetector> closed(
        "ShortDialogClosed", DetectorToFinder<ShortDialogDetector>::FinderType::GONE, 100ms
    );
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            ssf_press_left_joystick(context, {0, +1}, 200ms, 2000ms, 0ms);
            ssf_press_button(context, BUTTON_B, 0ms, 80ms, 0ms);
            pbf_wait(context, 1800ms);
        },
        {{closed}}
    );
    if (ret < 0){
        failure = "the menu's dialogue box did not close before running up to the " + STRING_POKEMON;
        return false;
    }

    //  Getting close to the Pokemon stops the player and brings up its dialogue box.
    //  Wait a little longer than usual to be sure of the box, since the way up is bright.
    DetectorToFinder<ShortDialogDetector> dialog("ShortDialogWatcher", 500ms);
    ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_move_left_joystick(context, {0, +1}, 30s, 0ms);
        },
        {{dialog}}
    );
    if (ret < 0){
        failure = "the " + STRING_POKEMON + "'s dialogue box did not come up after running up to it";
        return false;
    }
    return true;
}


}
}
}
