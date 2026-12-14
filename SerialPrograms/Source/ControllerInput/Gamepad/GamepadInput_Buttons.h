/*  Standard Gamepad Buttons
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      Device-independent gamepad buttons. These are named by their physical
 *      position (SDL's convention), not by the labels printed on the device.
 *
 */

#ifndef PokemonAutomation_ControllerInput_Gamepad_GamepadInput_Buttons_H
#define PokemonAutomation_ControllerInput_Gamepad_GamepadInput_Buttons_H

#include <stdint.h>
#include "Common/Cpp/Options/EnumDropdownDatabase.h"

namespace PokemonAutomation{


enum class GamepadButton : uint8_t{
    NONE,
    SOUTH,
    EAST,
    WEST,
    NORTH,
    BACK,
    GUIDE,
    START,
    LEFT_STICK,
    RIGHT_STICK,
    LEFT_SHOULDER,
    RIGHT_SHOULDER,
    LEFT_TRIGGER,
    RIGHT_TRIGGER,
    DPAD_UP,
    DPAD_DOWN,
    DPAD_LEFT,
    DPAD_RIGHT,
    MISC1,
    LEFT_PADDLE1,
    RIGHT_PADDLE1,
    LEFT_PADDLE2,
    RIGHT_PADDLE2,
    TOUCHPAD,
    END,
};
static_assert((size_t)GamepadButton::END <= 32, "GamepadInputState stores the buttons in a 32-bit mask.");


const EnumDropdownDatabase<GamepadButton>& GamepadButton_Database();



}
#endif
