/*  Nintendo Switch Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_ProconSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{




ProconSettingsTable::ProconSettingsTable()
    : Base(
        controller_settings_description("Pro Controller"),
        LockMode::UNLOCK_WHILE_RUNNING
    )
{}
std::vector<std::string> ProconSettingsTable::make_header() const{
    return std::vector<std::string>{
        "Name",
        "MAC Address",
        "Button",
        "Body",
        "Left Grip",
        "Right Grip",
        "",
        "Quick Select",
    };
}




}
}