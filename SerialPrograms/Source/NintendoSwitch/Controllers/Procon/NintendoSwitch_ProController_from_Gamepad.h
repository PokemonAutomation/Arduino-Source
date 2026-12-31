/*  Controller Mapping: Gamepad -> Procon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ProController_from_Gamepad_H
#define PokemonAutomation_NintendoSwitch_ProController_from_Gamepad_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/FloatingPointOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "ControllerInput/Gamepad/GamepadInput_Buttons.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
#include "NintendoSwitch_ProControllerState.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


class ProControllerFromGamepadTableRow : public EditableTableRow{
public:
    ProControllerFromGamepadTableRow(EditableTableOption& parent_table);
    ProControllerFromGamepadTableRow(
        EditableTableOption& parent_table,
        bool advanced_mode,
        std::string description,
        GamepadButton gamepad_button,
        const ProControllerState& state
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;
    ProControllerState snapshot() const;

    void set_advanced_mode(bool enabled);

private:
    std::atomic<bool> m_advanced_mode;

public:
    StringCell label;
    EnumDropdownCell<GamepadButton> gamepad_button;
    SimpleIntegerCell<ButtonFlagType> buttons;
    //  Joystick coordinates: +x is right, +y is up.
    FloatingPointCell dpad_x;
    FloatingPointCell dpad_y;
    FloatingPointCell left_stick_x;
    FloatingPointCell left_stick_y;
    FloatingPointCell right_stick_x;
    FloatingPointCell right_stick_y;
};



class ProControllerFromGamepadTable : public EditableTableOption_t<ProControllerFromGamepadTableRow>{
public:
    ProControllerFromGamepadTable();
    virtual std::vector<std::string> make_header() const override;

    bool advanced_mode() const{ return m_advanced_mode.load(std::memory_order_relaxed); }
    void set_advanced_mode(bool enabled);

    std::unique_ptr<EditableTableRow> make_mapping(
        std::string description,
        GamepadButton gamepad_button,
        const ProControllerState& state
    );
    std::vector<std::unique_ptr<EditableTableRow>> make_defaults();

private:
    std::atomic<bool> m_advanced_mode;
};




}
}
#endif
