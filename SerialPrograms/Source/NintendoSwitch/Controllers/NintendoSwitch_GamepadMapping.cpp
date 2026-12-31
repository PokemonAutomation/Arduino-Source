/*  Nintendo Gamepad Mapping
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_GamepadMapping.h"

namespace PokemonAutomation{
namespace NintendoSwitch{




GamepadMappingOption::~GamepadMappingOption(){
    ADVANCED_MODE.remove_listener(*this);
}
GamepadMappingOption::GamepadMappingOption()
    : BatchOption(LockMode::UNLOCK_WHILE_RUNNING)
    , DESCRIPTION(
        "The following table is the mapping of gamepad buttons to Switch controller presses. "
        "If you wish to remap a button, pick the desired gamepad button in the \"Gamepad Button\" column. "
        "You do not need to edit any of the other columns. "
        "Gamepad buttons are named by their physical position, not by the label printed on them.<br><br>"
        "The analog sticks are not part of this table. The gamepad's left and right sticks "
        "always control the Pro Controller's left and right sticks, the left stick controls "
        "the left Joycon and the right stick controls the right Joycon. "
        "A mapping that moves a stick overrides that analog stick while its button is held."
        "<br><br>"
        "Advanced users are free to edit the rest of the table. You can create "
        "new mappings or mappings that result in multiple buttons."
    )
    , ADVANCED_MODE(
        "Unlock entire table (Advanced Mode):",
        LockMode::UNLOCK_WHILE_RUNNING,
        false
    )
    , LEFT_JOYCON2(true)
    , RIGHT_JOYCON2(false)
{
    PA_ADD_STATIC(DESCRIPTION);
    PA_ADD_OPTION(ADVANCED_MODE);
    PA_ADD_OPTION(PRO_CONTROLLER2);
    PA_ADD_OPTION(LEFT_JOYCON2);
    PA_ADD_OPTION(RIGHT_JOYCON2);
    ADVANCED_MODE.add_listener(*this);
}


void GamepadMappingOption::load_json(const JsonValue& json){
    BatchOption::load_json(json);
    GamepadMappingOption::on_config_value_changed(this);
}
void GamepadMappingOption::on_config_value_changed(void* object){
    PRO_CONTROLLER2.set_advanced_mode(ADVANCED_MODE);
    LEFT_JOYCON2.set_advanced_mode(ADVANCED_MODE);
    RIGHT_JOYCON2.set_advanced_mode(ADVANCED_MODE);
}




}
}
