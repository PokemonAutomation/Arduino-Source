/*  BDSP Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_Navigation_H
#define PokemonAutomation_PokemonBDSP_Navigation_H

#include <functional>
#include <optional>
#include "Common/Cpp/Time.h"
#include "CommonFramework/Tools/VideoStream.h"
#include "Controllers/Joystick.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP/Inference/PokemonBDSP_BagDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuCursorDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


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
//  Returns false if the screen stayed faded.
bool wait_until_shown(
    VideoStream& stream, ProControllerContext& context,
    ScreenFade fade = ScreenFade::Black,
    Milliseconds timeout = std::chrono::milliseconds(15000)
);

//  Walk until the screen fades out, then wait until the next area shows.
bool walk_to_next_area(
    VideoStream& stream, ProControllerContext& context,
    const JoystickPosition& direction,
    ScreenFade fade = ScreenFade::Black
);

//  Run "command" until the screen fades out to either color.
//  Returns the color, or std::nullopt if the command finished first.
std::optional<ScreenFade> run_until_faded(
    VideoStream& stream, ProControllerContext& context,
    const std::function<void(ProControllerContext& context)>& command
);

//  With the screen faded out, wait until an area shows and the screen doesn't fade again for "quiet".
//  B is mashed meanwhile, to clear any dialogue.
//  This is for when several fades come one after another.
//  Returns false if the screen stayed faded, or never stopped fading.
bool wait_until_fades_end(
    VideoStream& stream, ProControllerContext& context,
    ScreenFade fade, Milliseconds quiet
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
