/*  Nintendo Switch Joy-Con Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_JoyconSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{




JoyconSettingsTable::JoyconSettingsTable(ControllerType controller)
    : Base(
        controller_settings_description(
            controller == ControllerType::NintendoSwitch_WirelessLeftJoycon
                ? "Left Joy-Con" : "Right Joy-Con"
        ),
        LockMode::UNLOCK_WHILE_RUNNING
    )
    , m_controller(controller)
{}
std::vector<std::string> JoyconSettingsTable::make_header() const{
    return std::vector<std::string>{
        "Name",
        "MAC Address",
        "Button",
        "Body",
        "",
        "Quick Select",
    };
}




}
}