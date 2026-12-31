/*  Virtual Controller State
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_VirtualControllerState_H
#define PokemonAutomation_NintendoSwitch_VirtualControllerState_H

//#include "Controllers/KeyboardInput/KeyboardInput.h"
#include "NintendoSwitch_ControllerButtons.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


class JoyconState;


struct JoyconDeltas{
    Button buttons = BUTTON_NONE;
    int joystick_x = 0;
    int joystick_y = 0;

    void operator+=(const JoyconDeltas& x);

    //  Returns true if neutral.
    bool to_state(JoyconState& state) const;
};






}
}
#endif
