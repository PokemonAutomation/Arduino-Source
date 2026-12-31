/*  Virtual Controller State
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

//#include "Common/Cpp/Json/JsonObject.h"
#include "Joycon/NintendoSwitch_JoyconState.h"
#include "NintendoSwitch_VirtualControllerState.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{

using namespace std::chrono_literals;







void JoyconDeltas::operator+=(const JoyconDeltas& x){
    buttons |= x.buttons;
    joystick_x += x.joystick_x;
    joystick_y += x.joystick_y;
}
bool JoyconDeltas::to_state(JoyconState& state) const{
    bool neutral;

    state.buttons = buttons;
    neutral = buttons == 0;

    state.joystick.x = 0;
    state.joystick.y = 0;
    if (joystick_x != 0 || joystick_y != 0){
        neutral = false;
        int mag = std::abs(joystick_x) > std::abs(joystick_y)
            ? std::abs(joystick_x)
            : std::abs(joystick_y);
        state.joystick.x = (double)joystick_x / mag;
        state.joystick.y = -(double)joystick_y / mag;
    }

    return neutral;
}











}
}
