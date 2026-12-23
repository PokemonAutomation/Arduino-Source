/*  BDSP Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <cstdlib>
#include <functional>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/DateManip/NintendoSwitch_DateManip.h"
#include "NintendoSwitch/Programs/DateSpam/NintendoSwitch_HomeToDateTime.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP_Navigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


static bool is_red(uint32_t pixel, int min_red, int lead){
    int r = (pixel >> 16) & 255;
    int g = (pixel >> 8) & 255;
    int b = pixel & 255;
    return r > min_red && r > g + lead && r > b + lead;
}


int bag_pocket_position(const ImageViewRGB32& frame){
    if (!frame){
        return 0;
    }
    int selected = 0;
    for (int pocket = 1; pocket <= 8; pocket++){
        //  The lower left edge of each tab, below the red NEW badge.
        //  Red when the tabs have focus, blue when the item list does.
        ImageViewRGB32 edge = extract_box_reference(
            frame, ImageFloatBox(0.570 + (pocket - 1) * 0.0421, 0.098, 0.0045, 0.021)
        );
        size_t colored = 0;
        for (size_t y = 0; y < edge.height(); y++){
            for (size_t x = 0; x < edge.width(); x++){
                uint32_t pixel = edge.pixel(x, y);
                int r = (pixel >> 16) & 255;
                int g = (pixel >> 8) & 255;
                int b = pixel & 255;
                colored += is_red(pixel, 160, 60) || (b > 160 && b > r + 40 && b > g + 20);
            }
        }
        double pixels = (double)edge.width() * edge.height();
        if (pixels > 0 && colored / pixels >= 0.18){
            if (selected != 0){
                return 0;
            }
            selected = pocket;
        }
    }
    return selected;
}


int bag_cursor_position(const ImageViewRGB32& frame){
    if (!frame){
        return 0;
    }
    //  A narrow strip down the left side of the red border around the selected row,
    //  split into the seven row bands.
    ImageViewRGB32 strip = extract_box_reference(frame, ImageFloatBox(0.431, 0.229, 0.005, 0.470));
    double best = 0;
    double second = 0;
    int position = 0;
    for (int row = 0; row < 7; row++){
        size_t top = (size_t)(strip.height() * (row * 0.075 / 0.470));
        size_t bottom = (size_t)(strip.height() * ((row * 0.075 + 0.020) / 0.470));
        size_t red = 0;
        size_t total = 0;
        for (size_t y = top; y < bottom && y < strip.height(); y++){
            for (size_t x = 0; x < strip.width(); x++){
                uint32_t pixel = strip.pixel(x, y);
                int r = (pixel >> 16) & 255;
                int g = (pixel >> 8) & 255;
                int b = pixel & 255;
                red += r > 180 && g < 120 && b < 120;
                total++;
            }
        }
        double score = total == 0 ? 0 : (double)red / total;
        if (score > best){
            second = best;
            best = score;
            position = row + 1;
        }else if (score > second){
            second = score;
        }
    }
    return best >= 0.15 && best - second >= 0.10 ? position : 0;
}


//  Wait until "read" gives the same nonzero answer on 3 frames in a row.
static int read_steady(
    VideoStream& stream, ProControllerContext& context,
    const std::function<int(const ImageViewRGB32&)>& read,
    std::chrono::milliseconds timeout
){
    context.wait_for_all_requests();
    WallClock deadline = current_time() + timeout;
    int previous = 0;
    size_t streak = 0;
    while (current_time() < deadline){
        VideoSnapshot frame = stream.video().snapshot();
        int value = frame ? read(*frame.frame) : 0;
        streak = value != 0 && value == previous ? streak + 1 : 1;
        previous = value;
        if (value != 0 && streak >= 3){
            return value;
        }
        context.wait_for(100ms);
    }
    return 0;
}


//  Where "item" sits among the visible menu icons, which fill rows of four.
//  -1 if a menu with "icons" icons doesn't have it.
static int menu_slot(MenuCursorPosition item, int icons){
    //  The same layouts MenuCursorDetector reads: the menu gains icons as the story goes on,
    //  and Options (then Mystery Gift) stays at the end.
    using M = MenuCursorPosition;
    static const M LAYOUTS[7][8] = {
        {M::BAG, M::OPTIONS},
        {M::POKEMON, M::BAG, M::OPTIONS},
        {M::POKEDEX, M::POKEMON, M::BAG, M::OPTIONS},
        {M::POKEDEX, M::POKEMON, M::BAG, M::CARD, M::OPTIONS},
        {M::POKEDEX, M::POKEMON, M::BAG, M::CARD, M::MAP, M::OPTIONS},
        {M::POKEDEX, M::POKEMON, M::BAG, M::CARD, M::MAP, M::CAPSULES, M::OPTIONS},
        {M::POKEDEX, M::POKEMON, M::BAG, M::CARD, M::MAP, M::CAPSULES, M::OPTIONS, M::MYSTERYGIFT},
    };
    if (icons < 2 || icons > 8){
        return -1;
    }
    for (int slot = 0; slot < icons; slot++){
        if (LAYOUTS[icons - 2][slot] == item){
            return slot;
        }
    }
    return -1;
}


bool move_menu_cursor_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target){
    MenuCursorDetector detector;
    int icons = 0;
    auto read_cursor = [&](const ImageViewRGB32& frame){
        int count = 0;
        MenuCursorPosition at = detector.detect(frame, &count);
        if (at == MenuCursorPosition::UNKNOWN){
            return 0;
        }
        icons = count;
        return (int)at + 1;
    };

    for (size_t attempt = 0; attempt < 3; attempt++){
        int read = read_steady(stream, context, read_cursor, 3000ms);
        if (read == 0){
            stream.log("Could not read the menu cursor.", COLOR_ORANGE);
            return false;
        }
        MenuCursorPosition current = (MenuCursorPosition)(read - 1);
        if (current == target){
            return true;
        }
        int from = menu_slot(current, icons);
        int to = menu_slot(target, icons);
        if (from < 0 || to < 0){
            stream.log(
                "The menu has no " + menu_cursor_to_string(target) + " icon with "
                + std::to_string(icons) + " icons shown.", COLOR_ORANGE
            );
            return false;
        }
        if (from / 4 != to / 4){
            pbf_press_dpad(context, from / 4 < to / 4 ? DPAD_DOWN : DPAD_UP, 80ms, 300ms);
            //  The lower row can be shorter, so the column lands where the game puts it.
            continue;
        }
        int steps = to % 4 - from % 4;
        for (int c = 0; c < std::abs(steps); c++){
            pbf_press_dpad(context, steps > 0 ? DPAD_RIGHT : DPAD_LEFT, 80ms, 300ms);
        }
    }
    int read = read_steady(stream, context, read_cursor, 3000ms);
    return read != 0 && (MenuCursorPosition)(read - 1) == target;
}

bool close_overworld_dialog(VideoStream& stream, ProControllerContext& context){
    ShortDialogDetector dialog;
    for (size_t attempt = 0; attempt < 5; attempt++){
        context.wait_for_all_requests();
        VideoSnapshot frame = stream.video().snapshot();
        if (frame && !dialog.detect(frame)){
            return true;
        }
        pbf_press_button(context, BUTTON_B, 100ms, 700ms);
    }
    context.wait_for_all_requests();
    VideoSnapshot frame = stream.video().snapshot();
    return frame && !dialog.detect(frame);
}

bool open_menu(VideoStream& stream, ProControllerContext& context){
    const size_t TRIES = 5;
    for (size_t c = 0; c < TRIES; c++){
        pbf_press_button(context, BUTTON_X, 160ms, 0ms);
        context.wait_for_all_requests();
        MenuWatcher menu;
        if (wait_until(stream, context, 3s, {{menu}}) == 0){
            context.wait_for(100ms);
            return true;
        }
        stream.log("The menu did not open (try " + std::to_string(c + 1) + " of "
            + std::to_string(TRIES) + ").", COLOR_ORANGE);
        //  Close whatever is in the way, or the menu if it opened without being seen.
        pbf_mash_button(context, BUTTON_B, 1s);
    }
    return false;
}

bool open_menu_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target){
    if (!open_menu(stream, context)){
        return false;
    }
    return move_menu_cursor_to(stream, context, target);
}


bool bag_navigate_to_pocket(VideoStream& stream, ProControllerContext& context, BagPocket pocket){
    int target = (int)pocket;
    for (size_t attempt = 0; attempt < 3; attempt++){
        int current = read_steady(stream, context, bag_pocket_position, 3000ms);
        if (current == 0){
            stream.log("Could not read which bag pocket is selected.", COLOR_ORANGE);
            return false;
        }
        if (current == target){
            return true;
        }
        //  The pockets wrap around; go the shorter way.
        int right = (target - current + 8) % 8;
        int left = (current - target + 8) % 8;
        DpadPosition direction = right <= left ? DPAD_RIGHT : DPAD_LEFT;
        int presses = right <= left ? right : left;
        for (int c = 0; c < presses; c++){
            pbf_press_dpad(context, direction, 80ms, 150ms);
        }
        pbf_wait(context, 350ms);
    }
    return read_steady(stream, context, bag_pocket_position, 3000ms) == target;
}


bool bag_select_first_item(VideoStream& stream, ProControllerContext& context){
    int row = read_steady(stream, context, bag_cursor_position, 3000ms);
    if (row == 0){
        stream.log("Could not read the bag cursor.", COLOR_ORANGE);
        return false;
    }

    //  Down from row 1 always moves the cursor, unless the pocket has only one item.
    if (row == 1){
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 200ms);
        int next = read_steady(stream, context, bag_cursor_position, 3000ms);
        if (next == 1){
            return true;
        }
        if (next == 0){
            stream.log("Could not read the bag cursor.", COLOR_ORANGE);
            return false;
        }
        row = next;
    }

    //  Up from the first item wraps around to the last one, which puts the cursor on a lower row.
    //  So go up one at a time until the cursor jumps down,
    //  then go down once to wrap back to the first item.
    //  Holding up would wrap and keep going.
    for (size_t c = 0; c < 200; c++){
        pbf_press_dpad(context, DPAD_UP, 80ms, 200ms);
        int next = read_steady(stream, context, bag_cursor_position, 3000ms);
        if (next == 0){
            stream.log("Could not read the bag cursor.", COLOR_ORANGE);
            return false;
        }
        if (next > row){
            pbf_press_dpad(context, DPAD_DOWN, 80ms, 200ms);
            row = read_steady(stream, context, bag_cursor_position, 3000ms);
            if (row != 1){
                stream.log(
                    "The bag cursor is on row " + std::to_string(row) + " after wrapping back "
                    "to the first item.", COLOR_ORANGE
                );
                return false;
            }
            return true;
        }
        row = next;
    }
    stream.log("The bag cursor never wrapped around to the last item.", COLOR_ORANGE);
    return false;
}


bool open_bag_on_first_item(
    VideoStream& stream, ProControllerContext& context, BagPocket pocket
){
    if (!open_menu_to(stream, context, MenuCursorPosition::BAG)){
        stream.log("Could not move the menu cursor to the bag.", COLOR_ORANGE);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 2000ms);
    if (!bag_navigate_to_pocket(stream, context, pocket)
        || !bag_select_first_item(stream, context)
    ){
        stream.log("Could not find the first item in the bag pocket.", COLOR_ORANGE);
        return false;
    }
    return true;
}

bool use_first_bag_item(
    VideoStream& stream, ProControllerContext& context, BagPocket pocket
){
    if (!open_bag_on_first_item(stream, context, pocket)){
        pbf_mash_button(context, BUTTON_B, 3s);
        return false;
    }
    //  The item's options, then "Use". Its message shows in the bag, which stays open.
    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
    pbf_press_button(context, BUTTON_A, 160ms, 2500ms);
    //  Close the message, the bag and the menu.
    pbf_mash_button(context, BUTTON_B, 5s);
    if (!close_overworld_dialog(stream, context)){
        stream.log("The item's message did not close.", COLOR_ORANGE);
        return false;
    }
    return true;
}

bool walk_until_faded(
    VideoStream& stream, ProControllerContext& context,
    const JoystickPosition& direction, ScreenFade fade, Milliseconds timeout
){
    BlackScreenWatcher black(
        COLOR_RED, {0.1, 0.1, 0.8, 0.8}, 100, 10,
        BlackScreenWatcher::FinderType::PRESENT, 0ms
    );
    DetectorToFinder<WhiteScreenDetector> white(
        "WhiteScreenWatcher", DetectorToFinder<WhiteScreenDetector>::FinderType::PRESENT, 0ms
    );
    VisualInferenceCallback& faded = fade == ScreenFade::White
        ? static_cast<VisualInferenceCallback&>(white)
        : static_cast<VisualInferenceCallback&>(black);
    int ret = run_until<ProControllerContext>(
        stream, context,
        [direction, timeout](ProControllerContext& context){
            pbf_move_left_joystick(context, direction, timeout, 0ms);
        },
        {{faded, 15ms}}
    );
    if (ret < 0){
        stream.log("The screen never faded out.", COLOR_ORANGE);
        return false;
    }
    return true;
}

double wait_until_shown(
    VideoStream& stream, ProControllerContext& context,
    WallClock faded_time, ScreenFade fade, Milliseconds timeout
){
    BlackScreenOverWatcher black_over;
    WhiteScreenOverWatcher white_over;
    VisualInferenceCallback& shown = fade == ScreenFade::White
        ? static_cast<VisualInferenceCallback&>(white_over)
        : static_cast<VisualInferenceCallback&>(black_over);
    if (wait_until(stream, context, timeout, {{shown, 15ms}}) < 0){
        stream.log("The screen never faded back in.", COLOR_ORANGE);
        return -1;
    }
    return std::chrono::duration<double>(current_time() - faded_time).count();
}


void set_clock_hour_from_home(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t hour
){
    DateReader reader(env.console);
    VideoOverlaySet overlays(env.console.overlay());
    reader.make_overlays(overlays);

    home_to_date_time(env.console, context, true);
    pbf_press_button(context, BUTTON_A, 160ms, 400ms);
    context.wait_for_all_requests();

    DateChangeWatcher window(env.console);
    if (wait_until(env.console, context, 10s, {window}) < 0){
        throw UserSetupError(env.logger(),
            "Could not open the Switch's date and time setting. Turn off \"Synchronize Clock "
            "via Internet\" in the system settings."
        );
    }
    context.wait_for(250ms);

    DateTime time = reader.read_date(env.logger(), env.console.video().snapshot()).second;
    time.hour = (int8_t)hour;
    time.minute = 0;
    reader.set_date(env.program_info(), env.console, context, time);

    //  Commit, then back to the Home menu.
    pbf_press_button(context, BUTTON_A, 160ms, 240ms);
    pbf_press_button(context, BUTTON_HOME, 160ms, ConsoleSettings::instance().SETTINGS_TO_HOME_DELAY0);
    context.wait_for_all_requests();
    env.log("Set the Switch's clock to " + std::to_string(hour) + ":00.", COLOR_BLUE);
}


}
}
}
