/*  Shortcut Direction
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Exceptions.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP_ShortcutDirection.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


const EnumDropdownDatabase<ShortcutDirection>& ShortcutDirection_Nullable(){
    static EnumDropdownDatabase<ShortcutDirection> database({
        {ShortcutDirection::NONE,   "none", "None"},
        {ShortcutDirection::UP,     "up", "Up"},
        {ShortcutDirection::RIGHT,  "right", "Right"},
        {ShortcutDirection::DOWN,   "down", "Down"},
        {ShortcutDirection::LEFT,   "left", "Left"},
    });
    return database;
}
const EnumDropdownDatabase<ShortcutDirection>& ShortcutDirection_Required(){
    static EnumDropdownDatabase<ShortcutDirection> database({
        {ShortcutDirection::UP,     "up", "Up"},
        {ShortcutDirection::RIGHT,  "right", "Right"},
        {ShortcutDirection::DOWN,   "down", "Down"},
        {ShortcutDirection::LEFT,   "left", "Left"},
    });
    return database;
}
const EnumDropdownDatabase<ShortcutDirection>& ShortcutDirection_NotUp(){
    static EnumDropdownDatabase<ShortcutDirection> database({
        {ShortcutDirection::RIGHT,  "right", "Right"},
        {ShortcutDirection::DOWN,   "down", "Down"},
        {ShortcutDirection::LEFT,   "left", "Left"},
    });
    return database;
}

JoystickPosition shortcut_joystick(ShortcutDirection direction){
    switch (direction){
    case ShortcutDirection::UP:     return {0, +1};
    case ShortcutDirection::RIGHT:  return {+1, 0};
    case ShortcutDirection::DOWN:   return {0, -1};
    case ShortcutDirection::LEFT:   return {-1, 0};
    default:                        return {0, 0};
    }
}



ShortcutDirectionOption::ShortcutDirectionOption(std::string label)
    : EnumDropdownOption<ShortcutDirection>(
        std::move(label),
        ShortcutDirection_Nullable(),
        LockMode::LOCK_WHILE_RUNNING,
        ShortcutDirection::NONE
    )
{}

void ShortcutDirectionOption::run(ProControllerContext& context, Milliseconds delay){
    double shortcut_x = 0;
    double shortcut_y = 0;
    switch (this->get()){
    case ShortcutDirection::NONE:
        pbf_press_button(context, BUTTON_PLUS, 160ms, 840ms);
        return;
    case ShortcutDirection::UP:     shortcut_y = +1; break;
    case ShortcutDirection::RIGHT:  shortcut_x = +1; break;
    case ShortcutDirection::DOWN:   shortcut_y = -1; break;
    case ShortcutDirection::LEFT:   shortcut_x = -1; break;
    default:
        throw InternalProgramError(
            nullptr, PA_CURRENT_FUNCTION,
            "Invalid shortcut value: " + std::to_string(current_value())
        );
    }

    pbf_mash_button(context, BUTTON_PLUS, 1000ms);
    pbf_move_right_joystick(context, {shortcut_x, shortcut_y}, 160ms, delay);
}


}
}
}
