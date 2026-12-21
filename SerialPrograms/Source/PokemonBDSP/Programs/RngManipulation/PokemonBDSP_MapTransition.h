/*  BDSP Map Transition
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_MapTransition_H
#define PokemonAutomation_PokemonBDSP_MapTransition_H

#include <string>
#include "Common/Cpp/Time.h"
#include "Controllers/Joystick.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Walk with the left joystick until the screen goes black, such as through a door.
//  "place" names where, for the log.
//  Returns false if the screen never went black.
bool walk_until_black(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const JoystickPosition& direction, const std::string& place,
    Milliseconds timeout = std::chrono::milliseconds(10000)
);

//  With the screen black, wait until the next area shows.
//  "black_time" is when the screen went black.
//  Returns the seconds it was black for, or -1 if it stayed black.
double wait_until_shown(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock black_time, const std::string& place,
    Milliseconds timeout = std::chrono::milliseconds(15000)
);


}
}
}
#endif
