/*  Shortcut Direction
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"

#ifndef PokemonAutomation_PokemonBDSP_ShortcutDirection_H
#define PokemonAutomation_PokemonBDSP_ShortcutDirection_H

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{



enum class ShortcutDirection{
    NONE,
    UP,
    RIGHT,
    DOWN,
    LEFT,
};
const EnumDropdownDatabase<ShortcutDirection>& ShortcutDirection_Nullable();
const EnumDropdownDatabase<ShortcutDirection>& ShortcutDirection_Required();

//  Right, down or left.
//  The RNG programs leave up empty, since they open the empty up slot to get a dialogue box.
const EnumDropdownDatabase<ShortcutDirection>& ShortcutDirection_NotUp();

//  The right joystick position that picks this slot in the registered item wheel.
//  NONE gives the neutral position.
JoystickPosition shortcut_joystick(ShortcutDirection direction);



class ShortcutDirectionOption : public EnumDropdownOption<ShortcutDirection>{
public:
    ShortcutDirectionOption(std::string label);

    void run(ProControllerContext& context, Milliseconds delay);

};



}
}
}
#endif
