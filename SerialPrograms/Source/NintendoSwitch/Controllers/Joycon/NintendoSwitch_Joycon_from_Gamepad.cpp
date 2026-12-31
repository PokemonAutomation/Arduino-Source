/*  Controller Mapping: Gamepad -> Joycon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_Joycon_from_Gamepad.h"
#include "NintendoSwitch_JoyconState.h"

namespace PokemonAutomation{
namespace NintendoSwitch{

namespace{

//  Convenience for the default mappings below.
JoyconState make_state(
    Button buttons = BUTTON_NONE,
    JoystickPosition joystick = JoystickPosition()
){
    JoyconState ret;
    ret.buttons = buttons;
    ret.joystick = joystick;
    return ret;
}

}





//  Match physical Nintendo positions, regardless of the input device's labels.
std::vector<std::unique_ptr<EditableTableRow>> JoyconFromGamepadTable::make_defaults(bool left){
    std::vector<std::unique_ptr<EditableTableRow>> ret;

    if (left){
        ret.emplace_back(make_mapping("Up",             GamepadButton::DPAD_UP,         make_state(BUTTON_UP)));
        ret.emplace_back(make_mapping("Right",          GamepadButton::DPAD_RIGHT,      make_state(BUTTON_RIGHT)));
        ret.emplace_back(make_mapping("Down",           GamepadButton::DPAD_DOWN,       make_state(BUTTON_DOWN)));
        ret.emplace_back(make_mapping("Left",           GamepadButton::DPAD_LEFT,       make_state(BUTTON_LEFT)));

        ret.emplace_back(make_mapping("L",              GamepadButton::LEFT_SHOULDER,   make_state(BUTTON_L)));
        ret.emplace_back(make_mapping("ZL",             GamepadButton::LEFT_TRIGGER,    make_state(BUTTON_ZL)));
        ret.emplace_back(make_mapping("JS-Click",       GamepadButton::LEFT_STICK,      make_state(BUTTON_LCLICK)));

        ret.emplace_back(make_mapping("-",              GamepadButton::BACK,            make_state(BUTTON_MINUS)));
        ret.emplace_back(make_mapping("Capture",        GamepadButton::MISC1,           make_state(BUTTON_CAPTURE)));

        ret.emplace_back(make_mapping("SL",             GamepadButton::LEFT_PADDLE1,    make_state(BUTTON_LEFT_SL)));
        ret.emplace_back(make_mapping("SR",             GamepadButton::LEFT_PADDLE2,    make_state(BUTTON_LEFT_SR)));
    }else{
        ret.emplace_back(make_mapping("A",              GamepadButton::EAST,            make_state(BUTTON_A)));
        ret.emplace_back(make_mapping("B",              GamepadButton::SOUTH,           make_state(BUTTON_B)));
        ret.emplace_back(make_mapping("X",              GamepadButton::NORTH,           make_state(BUTTON_X)));
        ret.emplace_back(make_mapping("Y",              GamepadButton::WEST,            make_state(BUTTON_Y)));

        ret.emplace_back(make_mapping("R",              GamepadButton::RIGHT_SHOULDER,  make_state(BUTTON_R)));
        ret.emplace_back(make_mapping("ZR",             GamepadButton::RIGHT_TRIGGER,   make_state(BUTTON_ZR)));
        ret.emplace_back(make_mapping("JS-Click",       GamepadButton::RIGHT_STICK,     make_state(BUTTON_RCLICK)));

        ret.emplace_back(make_mapping("+",              GamepadButton::START,           make_state(BUTTON_PLUS)));
        ret.emplace_back(make_mapping("Home",           GamepadButton::GUIDE,           make_state(BUTTON_HOME)));

        ret.emplace_back(make_mapping("SL",             GamepadButton::RIGHT_PADDLE2,   make_state(BUTTON_RIGHT_SL)));
        ret.emplace_back(make_mapping("SR",             GamepadButton::RIGHT_PADDLE1,   make_state(BUTTON_RIGHT_SR)));
    }

    return ret;
}









JoyconFromGamepadTableRow::JoyconFromGamepadTableRow(EditableTableOption& parent_table)
    : EditableTableRow(parent_table)
    , label(false, LockMode::UNLOCK_WHILE_RUNNING, "", "")
    , gamepad_button(GamepadButton_Database(), LockMode::UNLOCK_WHILE_RUNNING, GamepadButton::NONE)
    , buttons(LockMode::UNLOCK_WHILE_RUNNING, 0, 0, ((uint32_t)1 << TOTAL_BUTTONS) - 1)
    , joystick_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , joystick_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
{
    add_option(label, "Description");
    add_option(gamepad_button, "Gamepad Button");
    add_option(buttons, "Button Bit-Field");
    add_option(joystick_x, "Joystick x");
    add_option(joystick_y, "Joystick y");
    set_advanced_mode(static_cast<JoyconFromGamepadTable&>(parent_table).advanced_mode());
}
JoyconFromGamepadTableRow::JoyconFromGamepadTableRow(
    EditableTableOption& parent_table,
    bool advanced_mode,
    std::string description,
    GamepadButton gamepad_button,
    const JoyconState& state
)
    : JoyconFromGamepadTableRow(parent_table)
{
    label.set(std::move(description));
    this->gamepad_button.set(gamepad_button);
    buttons.set(state.buttons);
    //  The table cells are in screen coordinates (+y down); the state uses +y up.
    joystick_x.set((int8_t)state.joystick.x);
    joystick_y.set((int8_t)-state.joystick.y);
    set_advanced_mode(advanced_mode);
}
std::unique_ptr<EditableTableRow> JoyconFromGamepadTableRow::clone() const{
    std::unique_ptr<JoyconFromGamepadTableRow> ret(new JoyconFromGamepadTableRow(parent()));
    ret->label.set(label);
    ret->gamepad_button.set(gamepad_button);
    ret->buttons.set(buttons);
    ret->joystick_x.set(joystick_x);
    ret->joystick_y.set(joystick_y);
    ret->set_advanced_mode(m_advanced_mode.load(std::memory_order_relaxed));
    return ret;
}
JoyconState JoyconFromGamepadTableRow::snapshot() const{
    JoyconState ret;
    ret.buttons = (Button)buttons.current_value();
    //  The table cells are in screen coordinates (+y down); the state uses +y up.
    ret.joystick = JoystickPosition(joystick_x, -joystick_y);
    return ret;
}
void JoyconFromGamepadTableRow::set_advanced_mode(bool enabled){
    m_advanced_mode.store(enabled, std::memory_order_relaxed);
    ConfigOptionState state = enabled ? ConfigOptionState::ENABLED : ConfigOptionState::DISABLED;
    label.set_locked(!enabled);
    buttons.set_visibility(state);
    joystick_x.set_visibility(state);
    joystick_y.set_visibility(state);
}








JoyconFromGamepadTable::JoyconFromGamepadTable(bool left)
    : EditableTableOption_t<JoyconFromGamepadTableRow>(
        left ? "<b>Left Joycon:</b>" : "<b>Right Joycon:</b>",
        LockMode::UNLOCK_WHILE_RUNNING,
        make_defaults(left)
    )
    , m_advanced_mode(false)
{}
std::vector<std::string> JoyconFromGamepadTable::make_header() const{
    return std::vector<std::string>{
        "Description",
        "Gamepad Button",
        "Button Bit-Field",
        "Joystick x",
        "Joystick y",
    };
}
void JoyconFromGamepadTable::set_advanced_mode(bool enabled){
    m_advanced_mode.store(enabled, std::memory_order_relaxed);
    run_on_all_rows([enabled](JoyconFromGamepadTableRow& row){
        row.set_advanced_mode(enabled);
        return false;
    });
}


std::unique_ptr<EditableTableRow> JoyconFromGamepadTable::make_mapping(
    std::string description,
    GamepadButton gamepad_button,
    const JoyconState& state
){
    return std::make_unique<JoyconFromGamepadTableRow>(
        *this,
        m_advanced_mode.load(std::memory_order_relaxed),
        std::move(description),
        gamepad_button,
        state
    );
}




}
}
