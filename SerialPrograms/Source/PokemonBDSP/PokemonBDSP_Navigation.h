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

#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Tools/VideoStream.h"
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


//  With the menu open, move its cursor onto "target", without selecting it. Returns false
//  if the cursor cannot be read.
bool move_menu_cursor_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target);

//  From the overworld, open the menu and move its cursor onto "target", as above.
bool open_menu_to(VideoStream& stream, ProControllerContext& context, MenuCursorPosition target);

//  With the bag open, select "pocket". Returns false if the pocket cannot be read.
bool bag_navigate_to_pocket(VideoStream& stream, ProControllerContext& context, BagPocket pocket);

//  With the bag open, move the cursor to the first item of the current pocket.
bool bag_select_first_item(VideoStream& stream, ProControllerContext& context);


}
}
}
#endif
