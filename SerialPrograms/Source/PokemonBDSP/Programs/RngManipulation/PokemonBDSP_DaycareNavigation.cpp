/*  BDSP Day Care Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <atomic>
#include <chrono>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/Exceptions/FatalProgramException.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/Async/InferenceSession.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "CommonTools/VisualDetectors/FrozenImageDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_ItemWheelDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/Sounds/PokemonBDSP_ShinySoundDetector.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "PokemonBDSP/Programs/Eggs/PokemonBDSP_EggFeedback.h"
#include "PokemonBDSP/Programs/Eggs/PokemonBDSP_EggRoutines.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_DaycareNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


const ImageFloatBox YES_NO_BOX{0.50, 0.55, 0.40, 0.25};

//  Press A until a selection arrow shows in "box", looking before each press.
//  Returns false if it never appears.
static bool press_a_until_arrow(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& box, size_t presses
){
    for (size_t c = 0; c <= presses; c++){
        context.wait_for_all_requests();
        SelectionArrowFinder arrow(env.console.overlay(), box, COLOR_YELLOW);
        if (wait_until(env.console, context, 840ms, {{arrow}}) == 0){
            return true;
        }
        if (c < presses){
            pbf_press_button(context, BUTTON_A, 160ms, 0ms);
        }
    }
    return false;
}


bool drop_off_parents(SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t count){
    //  Watch for Yes/No dialogue. The box menu opens afterward.
    if (!press_a_until_arrow(env, context, YES_NO_BOX, 5)){
        env.log("The Day Care Lady never asked to raise a Pokemon.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 5s);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 160ms, 1500ms);
    pbf_wait(context, 1500ms);

    //  Select parents for dropoff.
    pbf_press_dpad(context, DPAD_LEFT, 160ms, 500ms);
    for (size_t c = 0; c < count; c++){
        pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
        if (!press_a_until_arrow(env, context, {0.05, 0.10, 0.90, 0.85}, 2)){
            env.log(
                "The options for parent " + std::to_string(c + 1) + " never came up.",
                COLOR_ORANGE
            );
            pbf_mash_button(context, BUTTON_B, 5s);
            return false;
        }
        pbf_press_button(context, BUTTON_A, 160ms, 800ms);
    }

    //  Pay for leaving the parents.
    if (!press_a_until_arrow(env, context, YES_NO_BOX, 8)){
        env.log("The Day Care Lady never asked to confirm leaving the parents.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 5s);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);

    //  Finish dialogue.
    pbf_mash_button(context, BUTTON_B, 5s);
    if (!close_overworld_dialog(env.console, context)){
        env.log("Could not close the Day Care Lady's dialogue.", COLOR_ORANGE);
        return false;
    }
    return true;
}


bool walk_until_repel_ends(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  Run left/right for most of the 180 steps.
    ShortDialogWatcher dialog;
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            for (size_t c = 0; c < 20; c++){
                ssf_press_button(context, BUTTON_B, 0ms, 1000ms, 0ms);
                pbf_press_dpad(context, c % 2 == 0 ? DPAD_LEFT : DPAD_RIGHT, 1000ms, 0ms);
            }
        },
        {dialog}
    );
    if (ret >= 0){
        env.log("The repel ran out earlier than expected. Make sure Super Repel is being used.", COLOR_ORANGE);
        return false;
    }

    //  Walk the last few steps.
    int ret2 = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            for (size_t c = 0; c < 20; c++){
                pbf_press_dpad(context, c % 2 == 0 ? DPAD_LEFT : DPAD_RIGHT, 2000ms, 0ms);
            }
        },
        {dialog}
    );
    if (ret2 < 0){
        env.log("The repel never ran out.", COLOR_ORANGE);
        return false;
    }
    return true;
}

bool close_repel_messages(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  B closes "wore off" and then says no to using another.
    pbf_press_button(context, BUTTON_B, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_B, 100ms, 1000ms);
    return close_overworld_dialog(env.console, context);
}


//  Walk through the door, and wait for the other side to show.
static bool walk_through_door(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const JoystickPosition& direction
){
    if (!walk_until_faded(env.console, context, direction)
        || wait_until_shown(env.console, context, current_time()) < 0
    ){
        return false;
    }
    pbf_wait(context, 500ms);
    return true;
}

bool line_up_and_exit_daycare(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t tries
){
    for (size_t c = 0; c < tries; c++){
        if (c > 0){
            env.log("Walking back up to the counter to line up again.", COLOR_ORANGE);
            pbf_press_dpad(context, DPAD_UP, 5000ms, 300ms);
        }
        //  Line up with the door.
        pbf_press_dpad(context, DPAD_RIGHT, 4000ms, 300ms);
        pbf_press_dpad(context, DPAD_LEFT, 300ms, 300ms);
        if (walk_through_door(env, context, {0, -1})){
            return true;
        }
    }
    return false;
}

bool enter_daycare(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    if (!walk_through_door(env, context, {0, 1})){
        return false;
    }
    pbf_press_dpad(context, DPAD_UP, 5000ms, 300ms);
    return true;
}

bool walk_to_daycare_man(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, double* black_seconds
){
    if (!walk_until_faded(env.console, context, {0, -1})){
        return false;
    }
    WallClock black_time = current_time();
    BlackScreenOverWatcher shown;
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_move_left_joystick(context, {1, -1}, 15000ms, 0ms);
        },
        {{shown, 15ms}}
    );
    if (ret < 0){
        env.log("The screen never faded back in.", COLOR_ORANGE);
        return false;
    }
    if (black_seconds != nullptr){
        *black_seconds = std::chrono::duration<double>(current_time() - black_time).count();
    }
    pbf_move_left_joystick(context, {1, -1}, 800ms, 0ms); //  controls are locked for a moment
    return true;
}

//  Talk to the day care man until the Yes/No box appears.
//  Returns false if he never offers an egg.
static bool reach_egg_selection(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  A short press each box up, then a longer one makes its text print faster.
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 250ms, 150ms);  //  box 1
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 200ms, 100ms);  //  box 2
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 250ms, 150ms);  //  box 3
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 200ms, 100ms);  //  box 4
    //  The press on the fourth box brings up the Yes/No dialogue.
    pbf_press_button(context, BUTTON_A, 160ms, 0ms);
    if (!press_a_until_arrow(env, context, YES_NO_BOX, 5)){
        env.log("The Day Care Man never offered an egg.", COLOR_ORANGE);
        return false;
    }
    return true;
}

bool collect_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock b_time, Milliseconds yes_after_b
){
    if (!reach_egg_selection(env, context)){
        pbf_mash_button(context, BUTTON_B, 8000ms);
        return false;
    }
    if (b_time != WallClock::min()){
        double asked = std::chrono::duration<double>(current_time() - b_time).count();
        double yes = std::chrono::duration<double>(yes_after_b).count();
        if (asked > yes){
            env.log("The Day Care Man asked too late for the pickup's timing.", COLOR_ORANGE);
        }else{
            context.wait_until(b_time + yes_after_b);
        }
    }
    //  Take the egg.
    pbf_mash_button(context, BUTTON_A, 1500ms);
    pbf_mash_button(context, BUTTON_B, 8000ms);
    return true;
}


//  Open the registered item wheel and pick the bike, which is in the "bike" slot.
//  Returns false if the wheel never opened or closed.
static bool get_on_bike(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, std::string& failure
){
    pbf_mash_button(context, BUTTON_PLUS, 1000ms);
    context.wait_for_all_requests();
    ItemWheelWatcher wheel_open(true);
    if (wait_until(env.console, context, 5000ms, {wheel_open}) < 0){
        failure = "The registered item wheel never opened.";
        return false;
    }
    //  Pick the bike, and press again if the wheel is still open.
    for (size_t c = 0; c < 3; c++){
        pbf_wait(context, 300ms);
        pbf_move_right_joystick(context, shortcut_joystick(bike), 160ms, 0ms);
        context.wait_for_all_requests();
        ItemWheelWatcher wheel_closed(false);
        if (wait_until(env.console, context, 1500ms, {wheel_closed}) >= 0){
            return true;
        }
        env.log("The registered item wheel is still open. Picking the bike again.", COLOR_ORANGE);
    }
    failure = "The registered item wheel never closed, so the bike was not picked.";
    return false;
}

bool hatch_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, Milliseconds timeout, std::string& failure
){
    WallClock deadline = current_time() + timeout;
    for (size_t c = 0; c < 10; c++){
        if (!get_on_bike(env, context, bike, failure)){
            return false;
        }
        pbf_wait(context, 800ms);
        //  Ride away from the door, to prevent accidentally entering the day care.
        pbf_move_left_joystick(context, {-1, 0}, 1000ms, 0ms);
        pbf_move_left_joystick(context, {0, -1}, 1000ms, 300ms);
        context.wait_for_all_requests();

        Milliseconds left = std::chrono::duration_cast<Milliseconds>(deadline - current_time());
        ShortDialogWatcher dialog;
        FrozenImageDetector frozen(COLOR_CYAN, {0, 0, 1, 0.5}, std::chrono::seconds(10), 20);
        BlackScreenWatcher door_black(
            COLOR_RED, {0.1, 0.1, 0.8, 0.8}, 100, 10,
            BlackScreenWatcher::FinderType::PRESENT, 0ms
        );
        int ret = left <= 0ms ? -1 : run_until<ProControllerContext>(
            env.console, context,
            [left](ProControllerContext& context){
                egg_spin(context, false, left);
            },
            {{dialog}, {frozen}, {door_black}}
        );
        switch (ret){
        case 0:
            env.log("The egg is hatching.");
            return true;
        case 1:
            failure = "The screen froze while spinning.";
            return false;
        case 2:
            break;
        default:
            failure = "No hatch after " + tostr_default(timeout.count() / 60000.) + " minutes of spinning.";
            return false;
        }

        env.log("The spin went into the Day Care. Walking back out to get on the bike again.", COLOR_ORANGE);
        BlackScreenOverWatcher shown;
        if (wait_until(env.console, context, 15000ms, {{shown, 15ms}}) < 0){
            failure = "The screen stayed black after the spin went into the Day Care.";
            return false;
        }
        pbf_wait(context, 500ms);
        if (!walk_through_door(env, context, {0, -1})){
            failure = "Could not walk back out after the spin went into the Day Care.";
            return false;
        }
    }
    failure = "The spin went into the Day Care too many times.";
    return false;
}


bool return_to_daycare_counter(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, std::string& failure
){
    if (!get_on_bike(env, context, bike, failure)){
        return false;
    }
    pbf_wait(context, 800ms);

    auto walk_to_door = [&](){
        pbf_move_left_joystick(context, {-1, 0}, 3000ms, 0ms);
        pbf_move_left_joystick(context, {0, +1}, 3000ms, 300ms);
        pbf_press_dpad(context, DPAD_RIGHT, 240ms, 200ms);
        pbf_press_dpad(context, DPAD_RIGHT, 240ms, 300ms);
    };

    walk_to_door();
    if (!walk_through_door(env, context, {0, 1}) || !walk_to_daycare_man(env, context)){
        failure = "Could not get to the Day Care Man.";
        return false;
    }
    if (reach_egg_selection(env, context)){
        env.log("Turning down the Day Care Man's egg.");
    }else{
        env.log("The Day Care Man had no egg.", COLOR_ORANGE);
    }
    pbf_mash_button(context, BUTTON_B, 5000ms);

    walk_to_door();
    if (!enter_daycare(env, context)){
        failure = "Could not go back into the Day Care.";
        return false;
    }
    return true;
}


bool pick_up_parent(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    if (!press_a_until_arrow(env, context, YES_NO_BOX, 5)){
        env.log("The Day Care Lady never asked about taking a Pokemon back.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 5s);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 1500ms);

    if (!press_a_until_arrow(env, context, {0.05, 0.10, 0.90, 0.85}, 3)){
        env.log("The Day Care Lady's list of Pokemon never came up.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 5s);
        return false;
    }
    pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);

    pbf_mash_button(context, BUTTON_B, 5s);
    if (!close_overworld_dialog(env.console, context)){
        env.log("Could not close the Day Care Lady's dialogue.", COLOR_ORANGE);
        return false;
    }
    return true;
}


bool hatch_egg_listening_for_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, Milliseconds timeout, VideoSnapshot& shiny_screenshot
){
    env.log("Getting on the bike and hatching the egg.", COLOR_BLUE);

    //  Listen for the shiny sound the whole time.
    std::atomic<bool> heard(false);
    ShinySoundDetector detector(env.console.logger(), [&](float){
        if (!heard.exchange(true)){
            shiny_screenshot = env.console.video().snapshot();
        }
        return false;
    });
    std::vector<PeriodicInferenceCallback> callbacks;
    callbacks.emplace_back(detector);

    try{
        CancellableHolder<CancellableScope> scope(static_cast<CancellableScope&>(context));
        InferenceSession session(scope, env.console, callbacks);
        std::string failure;
        if (!hatch_egg(env, context, bike, timeout, failure)){
            //  Stop instead of resetting, so the egg and the screen can be looked at.
            throw FatalProgramException(
                ErrorReportMode::SEND_ERROR_REPORT,
                "The egg did not hatch: " + failure,
                env.console
            );
        }
        //  The hatch has started, so this only finishes it.
        hatch_egg(env.console, context, timeout);
    }catch (OperationFailedException& e){
        //  Stop instead of resetting, so the egg and the screen can be looked at.
        throw FatalProgramException(
            ErrorReportMode::SEND_ERROR_REPORT,
            "The egg did not hatch: " + e.message(),
            env.console
        );
    }
    env.log(heard.load()
        ? "Heard the shiny sound while hatching."
        : "No shiny sound while hatching.",
        COLOR_BLUE
    );
    return heard.load();
}


void keep_hatched_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, uint8_t box_slot
){
    env.log("Putting the hatched " + STRING_POKEMON + " in box slot " + std::to_string(box_slot + 1)
        + ", turning down the next egg, taking the parent back and saving.", COLOR_BLUE);
    //  Back to the overworld, from the summary if it was read.
    pbf_mash_button(context, BUTTON_B, 5000ms);
    overworld_to_box(env.console, context);
    deposit_party_slot_to_coordinate(context, 1, box_slot / 6, box_slot % 6);
    box_to_overworld(env.console, context);

    std::string failure;
    if (!return_to_daycare_counter(env, context, bike, failure)){
        throw FatalProgramException(ErrorReportMode::SEND_ERROR_REPORT, failure, env.console);
    }
    if (!pick_up_parent(env, context)){
        throw FatalProgramException(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Could not take the parent back from the Day Care Lady.",
            env.console
        );
    }
    save_game(env.console, context);
    //  Back to the overworld.
    pbf_mash_button(context, BUTTON_B, 2000ms);
    context.wait_for_all_requests();
}


}
}
}
