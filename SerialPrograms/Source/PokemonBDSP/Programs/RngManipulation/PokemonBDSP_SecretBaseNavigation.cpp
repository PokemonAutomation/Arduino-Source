/*  BDSP Secret Base Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <optional>
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP_SecretBaseNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


bool enter_secret_base(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    env.log_info("Entering the secret base.", COLOR_BLUE);
    //  Up to the doorway.
    pbf_press_dpad(context, DPAD_UP, 850ms, 200ms);
    std::optional<ScreenFade> fade = run_until_faded(
        env.console, context,
        [](ProControllerContext& context){
            //  Choose the doorway, and say yes to going in.
            pbf_mash_button(context, BUTTON_A, 15s);
        }
    );
    if (!fade){
        failure = "the screen never faded when entering the secret base";
        return false;
    }
    if (!wait_until_shown(env.console, context, *fade)){
        failure = "the screen stayed faded after entering the secret base";
        return false;
    }
    context.wait_for(1500ms);

    //  Move the camera in front of the player.
    pbf_press_button(context, BUTTON_Y, 100ms, 2000ms);
    context.wait_for_all_requests();
    return true;
}


BlinkSceneConfig secret_base_blink_scene(){
    BlinkSceneConfig scene;
    scene.press_retries = 3;
    scene.retry_press = [](ProControllerContext& context){
        //  B first, in case the camera had already moved.
        pbf_press_button(context, BUTTON_B, 100ms, 1500ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 2000ms);
    };
    return scene;
}


bool leave_secret_base_to_overworld(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    env.log_info("Leaving the secret base.", COLOR_BLUE);
    //  Move the camera back.
    pbf_press_button(context, BUTTON_B, 100ms, 1500ms);
    context.wait_for_all_requests();
    if (!walk_to_next_area(env.console, context, {0, -1})){
        failure = "could not leave the secret base";
        return false;
    }
    context.wait_for(1500ms);

    env.log_info("Leaving the Grand Underground.", COLOR_BLUE);
    for (size_t tries = 0; tries < 3; tries++){
        if (tries > 0){
            //  Close the menu.
            pbf_mash_button(context, BUTTON_B, 3s);
        }
        pbf_press_button(context, BUTTON_Y, 120ms, 0ms);
        context.wait_for_all_requests();
        SelectionArrowFinder arrow(env.console.overlay(), {0.05, 0.10, 0.90, 0.85}, COLOR_YELLOW);
        if (wait_until(env.console, context, 5s, {{arrow}}) < 0){
            env.log_warning("The menu from Y did not open.");
            continue;
        }
        //  "Go up" is the second option.
        pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
        std::optional<ScreenFade> fade = run_until_faded(
            env.console, context,
            [](ProControllerContext& context){
                //  Choose "Go up", and get through what follows.
                pbf_mash_button(context, BUTTON_A, 15s);
            }
        );
        if (!fade){
            env.log_warning("The screen did not fade after choosing to go up.");
            continue;
        }
        //  The way up may have more than one fade.
        if (!wait_until_fades_end(env.console, context, *fade, 4000ms)){
            failure = "the overworld did not show after leaving the Grand Underground";
            return false;
        }
        return true;
    }
    failure = "could not leave the Grand Underground";
    return false;
}


}
}
}
