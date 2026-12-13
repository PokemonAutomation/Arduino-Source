/*  Standard Gamepad Buttons
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "GamepadInput_Buttons.h"

namespace PokemonAutomation{


const EnumDropdownDatabase<GamepadButton>& GamepadButton_Database(){
    static const EnumDropdownDatabase<GamepadButton> database{
        {GamepadButton::NONE,           "none",             "None"},
        {GamepadButton::SOUTH,          "south",            "Bottom Face Button (Xbox A, PS Cross, Switch B)"},
        {GamepadButton::EAST,           "east",             "Right Face Button (Xbox B, PS Circle, Switch A)"},
        {GamepadButton::WEST,           "west",             "Left Face Button (Xbox X, PS Square, Switch Y)"},
        {GamepadButton::NORTH,          "north",            "Top Face Button (Xbox Y, PS Triangle, Switch X)"},
        {GamepadButton::BACK,           "back",             "Back (Xbox View, PS Share/Create, Switch -)"},
        {GamepadButton::GUIDE,          "guide",            "Guide (Xbox Button, PS Button, Switch Home)"},
        {GamepadButton::START,          "start",            "Start (Xbox Menu, PS Options, Switch +)"},
        {GamepadButton::LEFT_STICK,     "left-stick",       "Left-Stick Click"},
        {GamepadButton::RIGHT_STICK,    "right-stick",      "Right-Stick Click"},
        {GamepadButton::LEFT_SHOULDER,  "left-shoulder",    "Left Shoulder (Xbox LB, PS L1, Switch L)"},
        {GamepadButton::RIGHT_SHOULDER, "right-shoulder",   "Right Shoulder (Xbox RB, PS R1, Switch R)"},
        {GamepadButton::LEFT_TRIGGER,   "left-trigger",     "Left Trigger (Xbox LT, PS L2, Switch ZL)"},
        {GamepadButton::RIGHT_TRIGGER,  "right-trigger",    "Right Trigger (Xbox RT, PS R2, Switch ZR)"},
        {GamepadButton::DPAD_UP,        "dpad-up",          "Dpad Up"},
        {GamepadButton::DPAD_DOWN,      "dpad-down",        "Dpad Down"},
        {GamepadButton::DPAD_LEFT,      "dpad-left",        "Dpad Left"},
        {GamepadButton::DPAD_RIGHT,     "dpad-right",       "Dpad Right"},
        {GamepadButton::MISC1,          "misc1",            "Misc (Xbox Share, PS5 Microphone, Switch Capture)"},
        {GamepadButton::LEFT_PADDLE1,   "left-paddle1",     "Left Paddle 1"},
        {GamepadButton::RIGHT_PADDLE1,  "right-paddle1",    "Right Paddle 1"},
        {GamepadButton::LEFT_PADDLE2,   "left-paddle2",     "Left Paddle 2"},
        {GamepadButton::RIGHT_PADDLE2,  "right-paddle2",    "Right Paddle 2"},
        {GamepadButton::TOUCHPAD,       "touchpad",         "Touchpad Click (PS)"},
    };
    return database;
}



}
