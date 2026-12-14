/*  Controller Mapping: Gamepad -> Joycon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_Joycon_from_Gamepad_H
#define PokemonAutomation_NintendoSwitch_Joycon_from_Gamepad_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "ControllerInput/Gamepad/GamepadInput_Buttons.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


struct JoyconDeltas;




class JoyconFromGamepadTableRow : public EditableTableRow{
public:
    JoyconFromGamepadTableRow(EditableTableOption& parent_table);
    JoyconFromGamepadTableRow(
        EditableTableOption& parent_table,
        bool advanced_mode,
        std::string description,
        GamepadButton gamepad_button,
        const JoyconDeltas& deltas
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;
    JoyconDeltas snapshot() const;

    void set_advanced_mode(bool enabled);

private:
    std::atomic<bool> m_advanced_mode;

public:
    StringCell label;
    EnumDropdownCell<GamepadButton> gamepad_button;
    SimpleIntegerCell<ButtonFlagType> buttons;
    SimpleIntegerCell<int8_t> joystick_x;
    SimpleIntegerCell<int8_t> joystick_y;
};



class JoyconFromGamepadTable : public EditableTableOption_t<JoyconFromGamepadTableRow>{
public:
    JoyconFromGamepadTable(bool left);
    virtual std::vector<std::string> make_header() const override;

    bool advanced_mode() const{ return m_advanced_mode.load(std::memory_order_relaxed); }
    void set_advanced_mode(bool enabled);

    std::unique_ptr<EditableTableRow> make_mapping(
        std::string description,
        GamepadButton gamepad_button,
        const JoyconDeltas& deltas
    );
    std::vector<std::unique_ptr<EditableTableRow>> make_defaults(bool left);

private:
    std::atomic<bool> m_advanced_mode;
};




}
}
#endif
