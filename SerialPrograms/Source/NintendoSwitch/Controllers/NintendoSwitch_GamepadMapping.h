/*  Nintendo Gamepad Mapping
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_GamepadMapping_H
#define PokemonAutomation_NintendoSwitch_GamepadMapping_H

#include "Common/Cpp/Options/BatchOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController_from_Gamepad.h"
#include "NintendoSwitch/Controllers/Joycon/NintendoSwitch_Joycon_from_Gamepad.h"

namespace PokemonAutomation{
namespace NintendoSwitch{




class GamepadMappingOption : public BatchOption, private ConfigOption::Listener{
public:
    ~GamepadMappingOption();
    GamepadMappingOption();

private:
    virtual void load_json(const JsonValue& json) override;
    virtual void on_config_value_changed(void* object) override;

public:
    StaticTextOption DESCRIPTION;
    BooleanCheckBoxOption ADVANCED_MODE;
    ProControllerFromGamepadTable PRO_CONTROLLER2;
    JoyconFromGamepadTable LEFT_JOYCON2;
    JoyconFromGamepadTable RIGHT_JOYCON2;
};



}
}
#endif
