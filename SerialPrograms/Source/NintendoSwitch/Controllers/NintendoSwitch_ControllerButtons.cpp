/*  Nintendo Switch Controller Buttons
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <cmath>
#include "Common/Cpp/EnumStringMap.h"
#include "Common/Cpp/Strings/StringTools.h"
#include "NintendoSwitch_ControllerButtons.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{

const EnumStringMap<Button> BUTTON_STRINGS{
    {Button::BUTTON_NONE,              "none"},
    {Button::BUTTON_Y,                 "Y"},
    {Button::BUTTON_B,                 "B"},
    {Button::BUTTON_A,                 "A"},
    {Button::BUTTON_X,                 "X"},
    {Button::BUTTON_L,                 "L"},
    {Button::BUTTON_R,                 "R"},
    {Button::BUTTON_ZL,                "ZL"},
    {Button::BUTTON_ZR,                "ZR"},
    {Button::BUTTON_MINUS,             "-"},
    {Button::BUTTON_PLUS,              "+"},
    {Button::BUTTON_LCLICK,            "LJ"},
    {Button::BUTTON_RCLICK,            "RJ"},
    {Button::BUTTON_HOME,              "HOME"},
    {Button::BUTTON_HOME,              "Home"},
    {Button::BUTTON_CAPTURE,           "CAPTURE"},
    {Button::BUTTON_CAPTURE,           "Capture"},
    {Button::BUTTON_GR,                "GR"},
    {Button::BUTTON_GL,                "GL"},
    {Button::BUTTON_UP,                "Up"},
    {Button::BUTTON_RIGHT,             "Right"},
    {Button::BUTTON_DOWN,              "Down"},
    {Button::BUTTON_LEFT,              "Left"},
    {Button::BUTTON_LEFT_SL,           "Left-SL"},
    {Button::BUTTON_LEFT_SR,           "Left-SR"},
    {Button::BUTTON_RIGHT_SL,          "Right-SL"},
    {Button::BUTTON_RIGHT_SR,          "Right-SR"},
    {Button::BUTTON_C,                 "C"},
};    

const EnumStringMap<Button> BUTTON_CODE_STRINGS{
    {Button::BUTTON_NONE,              "BUTTON_NONE"},
    {Button::BUTTON_Y,                 "BUTTON_Y"},
    {Button::BUTTON_B,                 "BUTTON_B"},
    {Button::BUTTON_A,                 "BUTTON_A"},
    {Button::BUTTON_X,                 "BUTTON_X"},
    {Button::BUTTON_L,                 "BUTTON_L"},
    {Button::BUTTON_R,                 "BUTTON_R"},
    {Button::BUTTON_ZL,                "BUTTON_ZL"},
    {Button::BUTTON_ZR,                "BUTTON_ZR"},
    {Button::BUTTON_MINUS,             "BUTTON_MINUS"},
    {Button::BUTTON_PLUS,              "BUTTON_PLUS"},
    {Button::BUTTON_LCLICK,            "BUTTON_LCLICK"},
    {Button::BUTTON_RCLICK,            "BUTTON_RCLICK"},
    {Button::BUTTON_HOME,              "BUTTON_HOME"},
    {Button::BUTTON_CAPTURE,           "BUTTON_CAPTURE"},
    {Button::BUTTON_GR,                "BUTTON_GR"},
    {Button::BUTTON_GL,                "BUTTON_GL"},
    {Button::BUTTON_UP,                "BUTTON_UP"},
    {Button::BUTTON_RIGHT,             "BUTTON_RIGHT"},
    {Button::BUTTON_DOWN,              "BUTTON_DOWN"},
    {Button::BUTTON_LEFT,              "BUTTON_LEFT"},
    {Button::BUTTON_LEFT_SL,           "BUTTON_LEFT_SL"},
    {Button::BUTTON_LEFT_SR,           "BUTTON_LEFT_SR"},
    {Button::BUTTON_RIGHT_SL,          "BUTTON_RIGHT_SL"},
    {Button::BUTTON_RIGHT_SR,          "BUTTON_RIGHT_SR"},
    {Button::BUTTON_C,                 "BUTTON_C"},
};  


std::string button_to_string(Button button){
    std::string str;
    for (auto iter = BUTTON_STRINGS.begin(); iter != BUTTON_STRINGS.end(); ++iter){
        if (iter->first & button){
            str += iter->second + " ";
        }
    }

    if (str.empty()){
        str = BUTTON_STRINGS.get_string(BUTTON_NONE);
    }
    if (str.back() == ' '){
        str.pop_back();
    }
    return str;
}

Button string_to_button(std::string multi_button_string, const std::string& delim){
    std::vector<std::string> string_vector = StringTools::split(multi_button_string, delim);
    Button button_result = BUTTON_NONE;
    for (const std::string& button_string : string_vector){
        if (button_string.empty()){
            continue;
        }
        Button one_button = BUTTON_STRINGS.get_enum(button_string);
        button_result |= one_button;
    }

    return button_result;
}

std::string button_to_code_string(Button button){
    std::string str;
    std::string logical_or = " | ";
    for (auto iter = BUTTON_CODE_STRINGS.begin(); iter != BUTTON_CODE_STRINGS.end(); ++iter){
        if (iter->first & button){
            str += iter->second + logical_or;
        }
    }
    
    if (str.empty()){
        str = BUTTON_CODE_STRINGS.get_string(BUTTON_NONE);
    }
    if (str.substr(str.size() - logical_or.size()) == logical_or){ //  remove trailing " | "
        str = str.substr(0, str.size() - logical_or.size());
    }
    return str;
}

const EnumStringMap<DpadPosition> DPAD_STRINGS{
    {DpadPosition::DPAD_UP,              "up"},
    {DpadPosition::DPAD_UP_RIGHT,        "up-right"},
    {DpadPosition::DPAD_RIGHT,           "right"},
    {DpadPosition::DPAD_DOWN_RIGHT,      "down-right"},
    {DpadPosition::DPAD_DOWN,            "down"},
    {DpadPosition::DPAD_DOWN_LEFT,       "down-left"},
    {DpadPosition::DPAD_LEFT,            "left"},
    {DpadPosition::DPAD_UP_LEFT,         "up-left"},
    {DpadPosition::DPAD_NONE,            "none"},
}; 

const EnumStringMap<DpadPosition> DPAD_CODE_STRINGS{
    {DpadPosition::DPAD_UP,              "DPAD_UP"},
    {DpadPosition::DPAD_UP_RIGHT,        "DPAD_UP_RIGHT"},
    {DpadPosition::DPAD_RIGHT,           "DPAD_RIGHT"},
    {DpadPosition::DPAD_DOWN_RIGHT,      "DPAD_DOWN_RIGHT"},
    {DpadPosition::DPAD_DOWN,            "DPAD_DOWN"},
    {DpadPosition::DPAD_DOWN_LEFT,       "DPAD_DOWN_LEFT"},
    {DpadPosition::DPAD_LEFT,            "DPAD_LEFT"},
    {DpadPosition::DPAD_UP_LEFT,         "DPAD_UP_LEFT"},
    {DpadPosition::DPAD_NONE,            "DPAD_NONE"},
}; 


std::string dpad_to_string(DpadPosition dpad){
    try{
        return DPAD_STRINGS.get_string(dpad);
    }catch (ParseException&){
        return "unknown";
    }
}

const std::string& dpad_to_code_string(DpadPosition dpad){
    return DPAD_CODE_STRINGS.get_string(dpad);
}

DpadPosition string_to_dpad(std::string dpad_string){
    return DPAD_STRINGS.get_enum(dpad_string);
}


JoystickPosition dpad_to_joystick(DpadPosition dpad){
    const double diagonal = 1.0 / std::sqrt(2.0);
    switch (dpad){
    case DPAD_UP:          return JoystickPosition(0.0,          +1.0);
    case DPAD_UP_RIGHT:    return JoystickPosition(+diagonal,    +diagonal);
    case DPAD_RIGHT:       return JoystickPosition(+1.0,          0.0);
    case DPAD_DOWN_RIGHT:  return JoystickPosition(+diagonal,    -diagonal);
    case DPAD_DOWN:        return JoystickPosition(0.0,          -1.0);
    case DPAD_DOWN_LEFT:   return JoystickPosition(-diagonal,    -diagonal);
    case DPAD_LEFT:        return JoystickPosition(-1.0,          0.0);
    case DPAD_UP_LEFT:     return JoystickPosition(-diagonal,    +diagonal);
    case DPAD_NONE:        break;
    }
    return JoystickPosition();
}

DpadPosition joystick_to_dpad(const JoystickPosition& joystick){
    double mag_squared = joystick.x * joystick.x + joystick.y * joystick.y;
    if (mag_squared < 0.25){
        //  Magnitude less than 0.5. Treat as no Dpad press.
        return DPAD_NONE;
    }

    constexpr double PI = 3.14159265358979323851;

    //  Angle in degrees, counter-clockwise from +x (right).
    //  +y (up) is 90 degrees.
    double angle = std::atan2(joystick.y, joystick.x) * (180.0 / PI);
    if (angle < 0.0){
        angle += 360.0;
    }

    //  Sector index: 0 = right, 1 = up-right, 2 = up, etc.
    size_t sector = (size_t)std::lround(angle / 45.0) % 8;
    static const DpadPosition SECTORS[] = {
        DPAD_RIGHT,
        DPAD_UP_RIGHT,
        DPAD_UP,
        DPAD_UP_LEFT,
        DPAD_LEFT,
        DPAD_DOWN_LEFT,
        DPAD_DOWN,
        DPAD_DOWN_RIGHT,
    };
    return SECTORS[sector];
}


const std::string& player_number_to_string(ControllerPlayerNumber number){
    static const std::string STRINGS[] = {
        "Unknown",
        "Disconnected",
        "Player 1",
        "Player 2",
        "Player 3",
        "Player 4",
        "Player 5",
        "Player 6",
        "Player 7",
        "Player 8",
    };
    return STRINGS[(size_t)number];
}







}
}
