/*  Controller Mapping: Gamepad -> Procon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch/Controllers/NintendoSwitch_VirtualControllerState.h"
#include "NintendoSwitch_ProController_from_Gamepad.h"

namespace PokemonAutomation{
namespace NintendoSwitch{




//  Match physical Nintendo positions, regardless of the input device's labels.
std::vector<std::unique_ptr<EditableTableRow>> ProControllerFromGamepadTable::make_defaults(){
    std::vector<std::unique_ptr<EditableTableRow>> ret;

    ret.emplace_back(make_mapping("Dpad Up",        GamepadButton::DPAD_UP,         ProControllerDeltas{.dpad_x =  0, .dpad_y = -1}));
    ret.emplace_back(make_mapping("Dpad Right",     GamepadButton::DPAD_RIGHT,      ProControllerDeltas{.dpad_x = +1, .dpad_y =  0}));
    ret.emplace_back(make_mapping("Dpad Down",      GamepadButton::DPAD_DOWN,       ProControllerDeltas{.dpad_x =  0, .dpad_y = +1}));
    ret.emplace_back(make_mapping("Dpad Left",      GamepadButton::DPAD_LEFT,       ProControllerDeltas{.dpad_x = -1, .dpad_y =  0}));

    ret.emplace_back(make_mapping("A",              GamepadButton::EAST,            ProControllerDeltas{.buttons = BUTTON_A}));
    ret.emplace_back(make_mapping("B",              GamepadButton::SOUTH,           ProControllerDeltas{.buttons = BUTTON_B}));
    ret.emplace_back(make_mapping("X",              GamepadButton::NORTH,           ProControllerDeltas{.buttons = BUTTON_X}));
    ret.emplace_back(make_mapping("Y",              GamepadButton::WEST,            ProControllerDeltas{.buttons = BUTTON_Y}));

    ret.emplace_back(make_mapping("L",              GamepadButton::LEFT_SHOULDER,   ProControllerDeltas{.buttons = BUTTON_L}));
    ret.emplace_back(make_mapping("R",              GamepadButton::RIGHT_SHOULDER,  ProControllerDeltas{.buttons = BUTTON_R}));
    ret.emplace_back(make_mapping("ZL",             GamepadButton::LEFT_TRIGGER,    ProControllerDeltas{.buttons = BUTTON_ZL}));
    ret.emplace_back(make_mapping("ZR",             GamepadButton::RIGHT_TRIGGER,   ProControllerDeltas{.buttons = BUTTON_ZR}));

    ret.emplace_back(make_mapping("-",              GamepadButton::BACK,            ProControllerDeltas{.buttons = BUTTON_MINUS}));
    ret.emplace_back(make_mapping("+",              GamepadButton::START,           ProControllerDeltas{.buttons = BUTTON_PLUS}));

    ret.emplace_back(make_mapping("L-Click",        GamepadButton::LEFT_STICK,      ProControllerDeltas{.buttons = BUTTON_LCLICK}));
    ret.emplace_back(make_mapping("R-Click",        GamepadButton::RIGHT_STICK,     ProControllerDeltas{.buttons = BUTTON_RCLICK}));

    ret.emplace_back(make_mapping("Home",           GamepadButton::GUIDE,           ProControllerDeltas{.buttons = BUTTON_HOME}));
    ret.emplace_back(make_mapping("Capture",        GamepadButton::MISC1,           ProControllerDeltas{.buttons = BUTTON_CAPTURE}));

    return ret;
}









ProControllerFromGamepadTableRow::ProControllerFromGamepadTableRow(EditableTableOption& parent_table)
    : EditableTableRow(parent_table)
    , label(false, LockMode::UNLOCK_WHILE_RUNNING, "", "")
    , gamepad_button(GamepadButton_Database(), LockMode::UNLOCK_WHILE_RUNNING, GamepadButton::NONE)
    , buttons(LockMode::UNLOCK_WHILE_RUNNING, 0, 0, ((uint32_t)1 << TOTAL_BUTTONS) - 1)
    , dpad_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , dpad_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , left_stick_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , left_stick_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , right_stick_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , right_stick_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
{
    add_option(label, "Description");
    add_option(gamepad_button, "Gamepad Button");
    add_option(buttons, "Button Bit-Field");
    add_option(dpad_x, "Dpad x");
    add_option(dpad_y, "Dpad y");
    add_option(left_stick_x, "Left-Stick x");
    add_option(left_stick_y, "Left-Stick y");
    add_option(right_stick_x, "Right-Stick x");
    add_option(right_stick_y, "Right-Stick y");
    set_advanced_mode(static_cast<ProControllerFromGamepadTable&>(parent_table).advanced_mode());
}
ProControllerFromGamepadTableRow::ProControllerFromGamepadTableRow(
    EditableTableOption& parent_table,
    bool advanced_mode,
    std::string description,
    GamepadButton gamepad_button,
    const ProControllerDeltas& deltas
)
    : ProControllerFromGamepadTableRow(parent_table)
{
    label.set(std::move(description));
    this->gamepad_button.set(gamepad_button);
    buttons.set(deltas.buttons);
    dpad_x.set((int8_t)deltas.dpad_x);
    dpad_y.set((int8_t)deltas.dpad_y);
    left_stick_x.set((int8_t)deltas.left_x);
    left_stick_y.set((int8_t)deltas.left_y);
    right_stick_x.set((int8_t)deltas.right_x);
    right_stick_y.set((int8_t)deltas.right_y);
    set_advanced_mode(advanced_mode);
}
std::unique_ptr<EditableTableRow> ProControllerFromGamepadTableRow::clone() const{
    std::unique_ptr<ProControllerFromGamepadTableRow> ret(new ProControllerFromGamepadTableRow(parent()));
    ret->label.set(label);
    ret->gamepad_button.set(gamepad_button);
    ret->buttons.set(buttons);
    ret->dpad_x.set(dpad_x);
    ret->dpad_y.set(dpad_y);
    ret->left_stick_x.set(left_stick_x);
    ret->left_stick_y.set(left_stick_y);
    ret->right_stick_x.set(right_stick_x);
    ret->right_stick_y.set(right_stick_y);
    ret->set_advanced_mode(m_advanced_mode.load(std::memory_order_relaxed));
    return ret;
}
ProControllerDeltas ProControllerFromGamepadTableRow::snapshot() const{
    return {
        .buttons = (Button)buttons.current_value(),
        .dpad_x = dpad_x,
        .dpad_y = dpad_y,
        .left_x = left_stick_x,
        .left_y = left_stick_y,
        .right_x = right_stick_x,
        .right_y = right_stick_y,
    };
}
void ProControllerFromGamepadTableRow::set_advanced_mode(bool enabled){
    m_advanced_mode.store(enabled, std::memory_order_relaxed);
    ConfigOptionState state = enabled ? ConfigOptionState::ENABLED : ConfigOptionState::DISABLED;
    label.set_locked(!enabled);
    buttons.set_visibility(state);
    dpad_x.set_visibility(state);
    dpad_y.set_visibility(state);
    left_stick_x.set_visibility(state);
    left_stick_y.set_visibility(state);
    right_stick_x.set_visibility(state);
    right_stick_y.set_visibility(state);
}








ProControllerFromGamepadTable::ProControllerFromGamepadTable()
    : EditableTableOption_t<ProControllerFromGamepadTableRow>(
        "<b>Pro Controller:</b>",
        LockMode::UNLOCK_WHILE_RUNNING,
        make_defaults()
    )
    , m_advanced_mode(false)
{}
std::vector<std::string> ProControllerFromGamepadTable::make_header() const{
    return std::vector<std::string>{
        "Description",
        "Gamepad Button",
        "Button Bit-Field",
        "Dpad x",
        "Dpad y",
        "Left-Stick x",
        "Left-Stick y",
        "Right-Stick x",
        "Right-Stick y",
    };
}
void ProControllerFromGamepadTable::set_advanced_mode(bool enabled){
    m_advanced_mode.store(enabled, std::memory_order_relaxed);
    run_on_all_rows([enabled](ProControllerFromGamepadTableRow& row){
        row.set_advanced_mode(enabled);
        return false;
    });
}


std::unique_ptr<EditableTableRow> ProControllerFromGamepadTable::make_mapping(
    std::string description,
    GamepadButton gamepad_button,
    const ProControllerDeltas& deltas
){
    return std::make_unique<ProControllerFromGamepadTableRow>(
        *this,
        m_advanced_mode.load(std::memory_order_relaxed),
        std::move(description),
        gamepad_button,
        deltas
    );
}




}
}
