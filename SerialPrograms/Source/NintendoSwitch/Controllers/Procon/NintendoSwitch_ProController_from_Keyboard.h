/*  Controller Mapping: Keyboard -> Procon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ProController_from_Keyboard_H
#define PokemonAutomation_NintendoSwitch_ProController_from_Keyboard_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/FloatingPointOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "ControllerInput/Keyboard/KeyBindingOption.h"
#include "NintendoSwitch_ProControllerState.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


class ProControllerFromKeyboardTableRow : public EditableTableRow{
public:
    ProControllerFromKeyboardTableRow(EditableTableOption& parent_table);
    ProControllerFromKeyboardTableRow(
        EditableTableOption& parent_table,
        bool advanced_mode,
        std::string description,
        KeyboardKey key,
        const ProControllerState& state
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;
    ProControllerState snapshot() const;

    void set_advanced_mode(bool enabled);

private:
    std::atomic<bool> m_advanced_mode;

public:
    StringCell label;
    KeyboardHidBindingCell key;
    SimpleIntegerCell<ButtonFlagType> buttons;
    //  Joystick coordinates: +x is right, +y is up.
    FloatingPointCell dpad_x;
    FloatingPointCell dpad_y;
    FloatingPointCell left_stick_x;
    FloatingPointCell left_stick_y;
    FloatingPointCell right_stick_x;
    FloatingPointCell right_stick_y;
};



class ProControllerFromKeyboardTable : public EditableTableOption_t<ProControllerFromKeyboardTableRow>{
public:
    ProControllerFromKeyboardTable();
    virtual std::vector<std::string> make_header() const override;

    bool advanced_mode() const{ return m_advanced_mode.load(std::memory_order_relaxed); }
    void set_advanced_mode(bool enabled);

    std::unique_ptr<EditableTableRow> make_mapping(
        std::string description,
        KeyboardKey key,
        const ProControllerState& state
    );
    std::vector<std::unique_ptr<EditableTableRow>> make_defaults();

private:
    std::atomic<bool> m_advanced_mode;
};




}
}
#endif
