/*  Nintendo Switch Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The official color schemes. These are shared by the settings tables of all
 *  the controller types.
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ControllerSettings_H
#define PokemonAutomation_NintendoSwitch_ControllerSettings_H

#include <stdint.h>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "CommonTools/Options/StringSelectOption.h"
#include "Controllers/ControllerTypes.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


struct JoyconProfile;
struct ProControllerProfile;


//  Every color scheme can be applied to every controller type.
struct ControllerColors{
    std::string name;

    ControllerColors(std::string p_name)
        : name(std::move(p_name))
    {}
    virtual ~ControllerColors() = default;
    virtual void write_to_profile(ProControllerProfile& profile) const = 0;
    virtual void write_to_profile(JoyconProfile& profile, ControllerType controller) const = 0;
};

const std::vector<const ControllerColors*> OFFICIAL_CONTROLLER_COLORS();

//  The dropdown options. Index 0 is "Custom". The rest are
//  OFFICIAL_CONTROLLER_COLORS() in the same order.
const std::shared_ptr<const StringSelectDatabase>& CONTROLLER_DATABASE();

//  The names of the color schemes that are similar to the stock colors.
const std::set<std::string>& STOCK_LIKE_CONTROLLER_COLORS();


}
}
#endif
