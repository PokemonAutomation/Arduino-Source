/*  BDSP Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <cstdlib>
#include <functional>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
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
        //  The lower left edge of each tab, below the red NEW badge. Red when the tabs
        //  have focus, blue when the item list does.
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
    //  The same layouts MenuCursorDetector reads: the menu gains icons as the story
    //  goes on, and Options (then Mystery Gift) stays at the end.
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

bool open_menu_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target){
    overworld_to_menu(stream, context);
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

    //  Up from the first item wraps around to the last one, which puts the cursor on a
    //  lower row. So go up one at a time until the cursor jumps down, then go down once
    //  to wrap back to the first item. Holding up would wrap and keep going.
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


}
}
}
