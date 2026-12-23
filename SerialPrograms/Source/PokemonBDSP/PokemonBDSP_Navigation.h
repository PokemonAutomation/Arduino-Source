/*  BDSP Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The bag readers are ported from the BDSP AutoStory work (PR #1717,
 *  PokemonBDSP_AutoStoryTools.cpp) and can move to a shared place once it is merged.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_Navigation_H
#define PokemonAutomation_PokemonBDSP_Navigation_H

#include <string>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Tools/VideoStream.h"
#include "Controllers/Joystick.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuCursorDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Bag pockets, numbered left to right as the bag shows them.
enum class BagPocket{
    Medicine = 1,
    Balls = 2,
    BattleItems = 3,
    Berries = 4,
    OtherItems = 5,
    TMs = 6,
    Treasures = 7,
    KeyItems = 8,
};

//  Which pocket is selected (1-8), or 0 when it is not clear.
int bag_pocket_position(const ImageViewRGB32& frame);

//  Which of the seven visible item rows has the cursor (1-7), or 0 when it is not clear.
int bag_cursor_position(const ImageViewRGB32& frame);


//  In the overworld, close a dialogue box, such as the one Plus opens.
//  Returns false if it would not close.
bool close_overworld_dialog(VideoStream& stream, ProControllerContext& context);

//  In the overworld, open the menu with X.
//  Right after a reset the game may not take X yet, so this tries a few times.
//  Returns false if the menu never opened.
bool open_menu(VideoStream& stream, ProControllerContext& context);

//  With the menu open, move its cursor onto "target", without selecting it.
//  Returns false if the cursor cannot be read.
bool move_menu_cursor_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target);

//  From the overworld, open the menu and move its cursor onto "target", as above.
//  Returns false if the menu did not open or the cursor cannot be read.
bool open_menu_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target);

//  With the bag open, select "pocket". Returns false if the pocket cannot be read.
bool bag_navigate_to_pocket(VideoStream& stream, ProControllerContext& context, BagPocket pocket);

//  With the bag open, move the cursor to the first item of the current pocket.
bool bag_select_first_item(VideoStream& stream, ProControllerContext& context);


//  From the overworld, open the bag with its cursor on the first item in "pocket".
//  Returns false if that fails, possibly leaving the menu or bag open.
bool open_bag_on_first_item(VideoStream& stream, ProControllerContext& context, BagPocket pocket);

//  From the overworld, use the first item in "pocket".
bool use_first_bag_item(VideoStream& stream, ProControllerContext& context, BagPocket pocket);


//  The color the screen fades to between areas.
enum class ScreenFade{
    Black,
    White,
};

//  Walk with the left joystick until the screen fades out, such as through a door.
//  Returns false if the screen never faded.
bool walk_until_faded(
    VideoStream& stream, ProControllerContext& context,
    const JoystickPosition& direction,
    ScreenFade fade = ScreenFade::Black,
    Milliseconds timeout = std::chrono::milliseconds(10000)
);

//  With the screen faded out, wait until the next area shows.
//  "faded_time" is when the screen faded.
//  Returns the seconds it was faded for, or -1 if it stayed that way.
double wait_until_shown(
    VideoStream& stream, ProControllerContext& context,
    WallClock faded_time,
    ScreenFade fade = ScreenFade::Black,
    Milliseconds timeout = std::chrono::milliseconds(15000)
);


//  From the Home menu: set the Switch's clock to "hour":00,
//  keeping the date, and go back to the Home menu.
//  Throws if the clock is set from the internet, which blocks this.
void set_clock_hour_from_home(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t hour
);


}
}
}
#endif
