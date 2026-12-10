/*  BDSP Day Care Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "CommonTools/VisualDetectors/FrozenImageDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "PokemonBDSP/Inference/PokemonBDSP_ItemWheelDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/BoxSystem/PokemonBDSP_BoxDetector.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "PokemonBDSP/Programs/Eggs/PokemonBDSP_EggRoutines.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_DaycareNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


bool use_first_bag_item(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, BagPocket pocket
){
    if (!open_start_menu(env, context, 5)){
        env.log("Could not open the menu.", COLOR_ORANGE);
        return false;
    }
    if (!move_menu_cursor_to(env.console, context, MenuCursorPosition::BAG)){
        env.log("Could not move the menu cursor to the bag.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 2s);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 2000ms);
    if (!bag_navigate_to_pocket(env.console, context, pocket)
        || !bag_select_first_item(env.console, context)
    ){
        env.log("Could not find the first item in the bag pocket.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 3s);
        return false;
    }
    //  The item's options, then "Use". Its message shows in the bag, which stays open.
    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
    pbf_press_button(context, BUTTON_A, 160ms, 2500ms);
    //  Close the message, the bag and the menu.
    pbf_mash_button(context, BUTTON_B, 5s);
    if (!close_overworld_dialog(env, context)){
        env.log("The item's message did not close.", COLOR_ORANGE);
        return false;
    }
    return true;
}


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
    if (!close_overworld_dialog(env, context)){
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
    return close_overworld_dialog(env, context);
}


static double seconds_between(WallClock from, WallClock to){
    return std::chrono::duration<double>(to - from).count();
}

//  Returns false if the screen never goes black.
static bool walk_through_door(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const JoystickPosition& direction
){
    BlackScreenWatcher door_black(
        COLOR_RED, {0.1, 0.1, 0.8, 0.8}, 100, 10,
        BlackScreenWatcher::FinderType::PRESENT, 0ms
    );
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [direction](ProControllerContext& context){
            pbf_move_left_joystick(context, direction, 10000ms, 0ms);
        },
        {{door_black, 15ms}}
    );
    if (ret < 0){
        env.log("The screen never went black at the Day Care door.", COLOR_ORANGE);
        return false;
    }
    return true;
}

static double log_door_time(SingleSwitchProgramEnvironment& env, const std::string& side, WallClock black_time){
    double seconds = seconds_between(black_time, current_time());
    env.log("The " + side + " showed " + tostr_default(seconds) + "s after the screen went black.");
    return seconds;
}

static bool enter_exit(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const JoystickPosition& direction, const std::string& side
){
    if (!walk_through_door(env, context, direction)){
        return false;
    }
    WallClock black_time = current_time();
    BlackScreenOverWatcher shown;
    if (wait_until(env.console, context, 15000ms, {{shown, 15ms}}) < 0){
        env.log("The screen stayed black at the Day Care door.", COLOR_ORANGE);
        return false;
    }
    log_door_time(env, side, black_time);
    pbf_wait(context, 500ms);
    return true;
}

void line_up_with_door(ProControllerContext& context){
    pbf_press_dpad(context, DPAD_RIGHT, 4000ms, 300ms);
    pbf_press_dpad(context, DPAD_LEFT, 300ms, 300ms);
}

bool exit_daycare(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    return enter_exit(env, context, {0, -1}, "outside");
}

bool line_up_and_exit_daycare(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t tries
){
    for (size_t c = 0; c < tries; c++){
        if (c > 0){
            env.log("Walking back up to the counter to line up again.", COLOR_ORANGE);
            pbf_press_dpad(context, DPAD_UP, 5000ms, 300ms);
        }
        line_up_with_door(context);
        if (exit_daycare(env, context)){
            return true;
        }
    }
    return false;
}

bool enter_daycare(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    if (!enter_exit(env, context, {0, 1}, "inside")){
        return false;
    }
    pbf_press_dpad(context, DPAD_UP, 5000ms, 300ms);
    return true;
}

bool walk_to_daycare_man(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, double* black_seconds
){
    if (!walk_through_door(env, context, {0, -1})){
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
        env.log("The screen stayed black at the Day Care door.", COLOR_ORANGE);
        return false;
    }
    double seconds = log_door_time(env, "outside", black_time);
    if (black_seconds != nullptr){
        *black_seconds = seconds;
    }
    pbf_move_left_joystick(context, {1, -1}, 800ms, 0ms); // ~500 ms of "dead" time where controls are locked
    return true;
}

bool reach_egg_selection(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  A short press each box up, then a longer one makes its text print faster.
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 250ms, 150ms);  // box 1
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 200ms, 100ms);  // box 2
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 250ms, 150ms);  // box 3
    pbf_press_button(context, BUTTON_A, 120ms, 80ms);
    pbf_press_button(context, BUTTON_A, 200ms, 100ms);  // box 4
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
        double asked = seconds_between(b_time, current_time());
        double yes = std::chrono::duration<double>(yes_after_b).count();
        if (asked > yes){
            env.log("The Day Care Man asked about the egg " + tostr_default(asked)
                + "s after the B press, later than the yes at " + tostr_default(yes)
                + "s. The pickup is late too.", COLOR_ORANGE);
        }else{
            env.log("The Day Care Man asked about the egg " + tostr_default(asked)
                + "s after the B press. Answering at " + tostr_default(yes) + "s.");
            context.wait_until(b_time + yes_after_b);
        }
    }
    take_egg(context);
    return true;
}


void take_egg(ProControllerContext& context){
    pbf_mash_button(context, BUTTON_A, 1500ms);
    pbf_mash_button(context, BUTTON_B, 8000ms);
}


bool get_on_bike(SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure){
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
        pbf_move_right_joystick(context, {-1, 0}, 160ms, 0ms);
        context.wait_for_all_requests();
        ItemWheelWatcher wheel_closed(false);
        if (wait_until(env.console, context, 1500ms, {wheel_closed}) >= 0){
            return true;
        }
        env.log("The registered item wheel is still open. Pressing left again.", COLOR_ORANGE);
    }
    failure = "The registered item wheel never closed, so the bike was not picked.";
    return false;
}

bool hatch_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Milliseconds timeout, std::string& failure
){
    WallClock deadline = current_time() + timeout;
    for (size_t c = 0; c < 10; c++){
        if (!get_on_bike(env, context, failure)){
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
        if (!exit_daycare(env, context)){
            failure = "Could not walk back out after the spin went into the Day Care.";
            return false;
        }
    }
    failure = "The spin went into the Day Care too many times.";
    return false;
}


bool return_to_daycare_counter(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    if (!get_on_bike(env, context, failure)){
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
    if (!enter_exit(env, context, {0, 1}, "inside") || !walk_to_daycare_man(env, context)){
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
    if (!close_overworld_dialog(env, context)){
        env.log("Could not close the Day Care Lady's dialogue.", COLOR_ORANGE);
        return false;
    }
    return true;
}


bool open_box(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    if (!open_menu_to(env.console, context, MenuCursorPosition::POKEMON)){
        env.log("Could not move the menu cursor to the party.", COLOR_ORANGE);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 1500ms);
    pbf_press_button(context, BUTTON_R, 160ms, 0ms);
    context.wait_for_all_requests();
    BoxWatcher box;
    if (wait_until(env.console, context, 10s, {{box}}) < 0){
        env.log("The box never opened.", COLOR_ORANGE);
        return false;
    }
    context.wait_for(500ms);
    return true;
}


bool save_from_menu(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    overworld_to_menu(env.console, context);
    pbf_press_button(context, BUTTON_R, 160ms, 0ms);
    context.wait_for_all_requests();
    SelectionArrowFinder arrow(env.console.overlay(), YES_NO_BOX, COLOR_YELLOW);
    if (wait_until(env.console, context, 5000ms, {{arrow}}) < 0){
        env.log("The save question never came up.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 3s);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 0ms);
    pbf_mash_button(context, BUTTON_B, 5s);
    context.wait_for_all_requests();
    return true;
}


}
}
}
