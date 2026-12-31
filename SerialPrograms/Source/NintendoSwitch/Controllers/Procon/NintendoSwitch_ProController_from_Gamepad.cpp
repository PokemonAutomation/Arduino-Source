/*  Controller Mapping: Gamepad -> Procon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_ProController_from_Gamepad.h"

namespace PokemonAutomation{
namespace NintendoSwitch{

namespace{

//  Convenience for the default mappings below.
ProControllerState make_state(
    Button buttons = BUTTON_NONE,
    JoystickPosition dpad = JoystickPosition(),
    JoystickPosition left_joystick = JoystickPosition(),
    JoystickPosition right_joystick = JoystickPosition()
){
    ProControllerState ret;
    ret.buttons = buttons;
    ret.dpad = dpad;
    ret.left_joystick = left_joystick;
    ret.right_joystick = right_joystick;
    return ret;
}

}





//  Match physical Nintendo positions, regardless of the input device's labels.
std::vector<std::unique_ptr<EditableTableRow>> ProControllerFromGamepadTable::make_defaults(){
    std::vector<std::unique_ptr<EditableTableRow>> ret;

    ret.emplace_back(make_mapping("Dpad Up",        GamepadButton::DPAD_UP,         make_state(BUTTON_NONE, JoystickPosition(0, +1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Right",     GamepadButton::DPAD_RIGHT,      make_state(BUTTON_NONE, JoystickPosition(+1, 0), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down",      GamepadButton::DPAD_DOWN,       make_state(BUTTON_NONE, JoystickPosition(0, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Left",      GamepadButton::DPAD_LEFT,       make_state(BUTTON_NONE, JoystickPosition(-1, 0), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("A",              GamepadButton::EAST,            make_state(BUTTON_A, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("B",              GamepadButton::SOUTH,           make_state(BUTTON_B, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("X",              GamepadButton::NORTH,           make_state(BUTTON_X, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Y",              GamepadButton::WEST,            make_state(BUTTON_Y, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("L",              GamepadButton::LEFT_SHOULDER,   make_state(BUTTON_L, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("R",              GamepadButton::RIGHT_SHOULDER,  make_state(BUTTON_R, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("ZL",             GamepadButton::LEFT_TRIGGER,    make_state(BUTTON_ZL, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("ZR",             GamepadButton::RIGHT_TRIGGER,   make_state(BUTTON_ZR, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("-",              GamepadButton::BACK,            make_state(BUTTON_MINUS, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("+",              GamepadButton::START,           make_state(BUTTON_PLUS, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("L-Click",        GamepadButton::LEFT_STICK,      make_state(BUTTON_LCLICK, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("R-Click",        GamepadButton::RIGHT_STICK,     make_state(BUTTON_RCLICK, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("Home",           GamepadButton::GUIDE,           make_state(BUTTON_HOME, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Capture",        GamepadButton::MISC1,           make_state(BUTTON_CAPTURE, JoystickPosition(), JoystickPosition(), JoystickPosition())));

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
    const ProControllerState& state
)
    : ProControllerFromGamepadTableRow(parent_table)
{
    label.set(std::move(description));
    this->gamepad_button.set(gamepad_button);
    buttons.set(state.buttons);
    //  The table cells are in screen coordinates (+y down); the state uses +y up.
    dpad_x.set((int8_t)state.dpad.x);
    dpad_y.set((int8_t)-state.dpad.y);
    left_stick_x.set((int8_t)state.left_joystick.x);
    left_stick_y.set((int8_t)-state.left_joystick.y);
    right_stick_x.set((int8_t)state.right_joystick.x);
    right_stick_y.set((int8_t)-state.right_joystick.y);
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
ProControllerState ProControllerFromGamepadTableRow::snapshot() const{
    ProControllerState ret;
    ret.buttons = (Button)buttons.current_value();
    //  The table cells are in screen coordinates (+y down); the state uses +y up.
    ret.dpad = JoystickPosition(dpad_x, -dpad_y);
    ret.left_joystick = JoystickPosition(left_stick_x, -left_stick_y);
    ret.right_joystick = JoystickPosition(right_stick_x, -right_stick_y);
    return ret;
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
    const ProControllerState& state
){
    return std::make_unique<ProControllerFromGamepadTableRow>(
        *this,
        m_advanced_mode.load(std::memory_order_relaxed),
        std::move(description),
        gamepad_button,
        state
    );
}




}
}
