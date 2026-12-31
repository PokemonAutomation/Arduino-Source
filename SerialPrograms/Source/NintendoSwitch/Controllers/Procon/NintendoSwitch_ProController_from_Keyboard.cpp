/*  Controller Mapping: Keyboard -> Procon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_ProController_from_Keyboard.h"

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





std::vector<std::unique_ptr<EditableTableRow>> ProControllerFromKeyboardTable::make_defaults(){
    std::vector<std::unique_ptr<EditableTableRow>> ret;

    ret.emplace_back(make_mapping("Dpad Up",            KeyboardKey::KEY_I,      make_state(BUTTON_NONE, JoystickPosition(0, +1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Up+Right",      KeyboardKey::KEY_O,      make_state(BUTTON_NONE, JoystickPosition(+1, +1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Right",         KeyboardKey::KEY_L,      make_state(BUTTON_NONE, JoystickPosition(+1, 0), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down+Right",    KeyboardKey::KEY_COMMA,  make_state(BUTTON_NONE, JoystickPosition(+1, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down",          KeyboardKey::KEY_K,      make_state(BUTTON_NONE, JoystickPosition(0, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down+Left",     KeyboardKey::KEY_M,      make_state(BUTTON_NONE, JoystickPosition(-1, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Left",          KeyboardKey::KEY_J,      make_state(BUTTON_NONE, JoystickPosition(-1, 0), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Up+Left",       KeyboardKey::KEY_U,      make_state(BUTTON_NONE, JoystickPosition(-1, +1), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("Dpad Up",            KeyboardKey::KEY_KP_8,      make_state(BUTTON_NONE, JoystickPosition(0, +1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Up+Right",      KeyboardKey::KEY_KP_9,      make_state(BUTTON_NONE, JoystickPosition(+1, +1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Right",         KeyboardKey::KEY_KP_6,      make_state(BUTTON_NONE, JoystickPosition(+1, 0), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down+Right",    KeyboardKey::KEY_KP_3,      make_state(BUTTON_NONE, JoystickPosition(+1, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down",          KeyboardKey::KEY_KP_2,      make_state(BUTTON_NONE, JoystickPosition(0, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Down+Left",     KeyboardKey::KEY_KP_1,      make_state(BUTTON_NONE, JoystickPosition(-1, -1), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Left",          KeyboardKey::KEY_KP_4,      make_state(BUTTON_NONE, JoystickPosition(-1, 0), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Dpad Up+Left",       KeyboardKey::KEY_KP_7,      make_state(BUTTON_NONE, JoystickPosition(-1, +1), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("Left-Stick Up",      KeyboardKey::KEY_W,         make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(0, +1), JoystickPosition())));
    ret.emplace_back(make_mapping("Left-Stick Left",    KeyboardKey::KEY_A,         make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(-1, 0), JoystickPosition())));
    ret.emplace_back(make_mapping("Left-Stick Down",    KeyboardKey::KEY_S,         make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(0, -1), JoystickPosition())));
    ret.emplace_back(make_mapping("Left-Stick Right",   KeyboardKey::KEY_D,         make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(+1, 0), JoystickPosition())));
    ret.emplace_back(make_mapping("Right-Stick Up",     KeyboardKey::KEY_UP,        make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(), JoystickPosition(0, +1))));
    ret.emplace_back(make_mapping("Right-Stick Right",  KeyboardKey::KEY_RIGHT,     make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(), JoystickPosition(+1, 0))));
    ret.emplace_back(make_mapping("Right-Stick Down",   KeyboardKey::KEY_DOWN,      make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(), JoystickPosition(0, -1))));
    ret.emplace_back(make_mapping("Right-Stick Left",   KeyboardKey::KEY_LEFT,      make_state(BUTTON_NONE, JoystickPosition(), JoystickPosition(), JoystickPosition(-1, 0))));

    ret.emplace_back(make_mapping("Y",              KeyboardKey::KEY_SLASH,         make_state(BUTTON_Y, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("B",              KeyboardKey::KEY_LEFT_SHIFT,    make_state(BUTTON_B, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("B",              KeyboardKey::KEY_RIGHT_SHIFT,   make_state(BUTTON_B, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("B",              KeyboardKey::KEY_LEFT_CTRL,     make_state(BUTTON_B, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("B",              KeyboardKey::KEY_RIGHT_CTRL,    make_state(BUTTON_B, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("A",              KeyboardKey::KEY_ENTER,         make_state(BUTTON_A, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("A",              KeyboardKey::KEY_KP_ENTER,      make_state(BUTTON_A, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("X",              KeyboardKey::KEY_APOSTROPHE,    make_state(BUTTON_X, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("L",              KeyboardKey::KEY_Q,             make_state(BUTTON_L, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("R",              KeyboardKey::KEY_E,             make_state(BUTTON_R, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("ZL",             KeyboardKey::KEY_R,             make_state(BUTTON_ZL, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("R",              KeyboardKey::KEY_RIGHT_BRACE,   make_state(BUTTON_R, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("ZR",             KeyboardKey::KEY_BACKSLASH,     make_state(BUTTON_ZR, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("-",              KeyboardKey::KEY_MINUS,         make_state(BUTTON_MINUS, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("-",              KeyboardKey::KEY_KP_MINUS,      make_state(BUTTON_MINUS, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("+",              KeyboardKey::KEY_EQUAL,         make_state(BUTTON_PLUS, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("+",              KeyboardKey::KEY_KP_PLUS,       make_state(BUTTON_PLUS, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("L-Click",        KeyboardKey::KEY_C,             make_state(BUTTON_LCLICK, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("R-Click",        KeyboardKey::KEY_KP_0,          make_state(BUTTON_RCLICK, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("Home",           KeyboardKey::KEY_HOME,          make_state(BUTTON_HOME, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Home",           KeyboardKey::KEY_ESC,           make_state(BUTTON_HOME, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("Home",           KeyboardKey::KEY_H,             make_state(BUTTON_HOME, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("Capture",        KeyboardKey::KEY_INSERT,        make_state(BUTTON_CAPTURE, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("C (Switch 2)",   KeyboardKey::KEY_B,             make_state(BUTTON_C, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("GL (Switch 2)",  KeyboardKey::KEY_V,             make_state(BUTTON_GL, JoystickPosition(), JoystickPosition(), JoystickPosition())));
    ret.emplace_back(make_mapping("GR (Switch 2)",  KeyboardKey::KEY_DOT,           make_state(BUTTON_GR, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    ret.emplace_back(make_mapping("A+R (for CFW)",  KeyboardKey::KEY_Y,             make_state(BUTTON_A | BUTTON_R, JoystickPosition(), JoystickPosition(), JoystickPosition())));

    return ret;
}









ProControllerFromKeyboardTableRow::ProControllerFromKeyboardTableRow(EditableTableOption& parent_table)
    : EditableTableRow(parent_table)
    , label(false, LockMode::UNLOCK_WHILE_RUNNING, "", "")
    , key(LockMode::UNLOCK_WHILE_RUNNING)
    , buttons(LockMode::UNLOCK_WHILE_RUNNING, 0, 0, ((uint32_t)1 << TOTAL_BUTTONS) - 1)
    , dpad_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , dpad_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , left_stick_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , left_stick_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , right_stick_x(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
    , right_stick_y(LockMode::UNLOCK_WHILE_RUNNING, 0, -1, 1)
{
    add_option(label, "Description");
    add_option(key, "HID ID");
    add_option(buttons, "Button Bit-Field");
    add_option(dpad_x, "Dpad x");
    add_option(dpad_y, "Dpad y");
    add_option(left_stick_x, "Left-Stick x");
    add_option(left_stick_y, "Left-Stick y");
    add_option(right_stick_x, "Right-Stick x");
    add_option(right_stick_y, "Right-Stick y");
    set_advanced_mode(static_cast<ProControllerFromKeyboardTable&>(parent_table).advanced_mode());
}
ProControllerFromKeyboardTableRow::ProControllerFromKeyboardTableRow(
    EditableTableOption& parent_table,
    bool advanced_mode,
    std::string description,
    KeyboardKey key,
    const ProControllerState& state
)
    : ProControllerFromKeyboardTableRow(parent_table)
{
    label.set(std::move(description));
    this->key.set(key);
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
std::unique_ptr<EditableTableRow> ProControllerFromKeyboardTableRow::clone() const{
    std::unique_ptr<ProControllerFromKeyboardTableRow> ret(new ProControllerFromKeyboardTableRow(parent()));
    ret->label.set(label);
    ret->key.set((KeyboardKey)key);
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
ProControllerState ProControllerFromKeyboardTableRow::snapshot() const{
    ProControllerState ret;
    ret.buttons = (Button)buttons.current_value();
    //  The table cells are in screen coordinates (+y down); the state uses +y up.
    ret.dpad = JoystickPosition(dpad_x, -dpad_y);
    ret.left_joystick = JoystickPosition(left_stick_x, -left_stick_y);
    ret.right_joystick = JoystickPosition(right_stick_x, -right_stick_y);
    return ret;
}
void ProControllerFromKeyboardTableRow::set_advanced_mode(bool enabled){
    m_advanced_mode.store(enabled, std::memory_order_relaxed);
    if (enabled){
        label.set_locked(false);
        buttons.set_visibility(ConfigOptionState::ENABLED);
        dpad_x.set_visibility(ConfigOptionState::ENABLED);
        dpad_y.set_visibility(ConfigOptionState::ENABLED);
        left_stick_x.set_visibility(ConfigOptionState::ENABLED);
        left_stick_y.set_visibility(ConfigOptionState::ENABLED);
        right_stick_x.set_visibility(ConfigOptionState::ENABLED);
        right_stick_y.set_visibility(ConfigOptionState::ENABLED);
    }else{
        label.set_locked(true);
        buttons.set_visibility(ConfigOptionState::DISABLED);
        dpad_x.set_visibility(ConfigOptionState::DISABLED);
        dpad_y.set_visibility(ConfigOptionState::DISABLED);
        left_stick_x.set_visibility(ConfigOptionState::DISABLED);
        left_stick_y.set_visibility(ConfigOptionState::DISABLED);
        right_stick_x.set_visibility(ConfigOptionState::DISABLED);
        right_stick_y.set_visibility(ConfigOptionState::DISABLED);
    }
}








ProControllerFromKeyboardTable::ProControllerFromKeyboardTable()
    : EditableTableOption_t<ProControllerFromKeyboardTableRow>(
        "<b>Pro Controller:</b>",
        LockMode::UNLOCK_WHILE_RUNNING,
        make_defaults()
    )
    , m_advanced_mode(false)
{}
std::vector<std::string> ProControllerFromKeyboardTable::make_header() const{
    return std::vector<std::string>{
        "Description",
        "Keyboard HID ID",
        "Button Bit-Field",
        "Dpad x",
        "Dpad y",
        "Left-Stick x",
        "Left-Stick y",
        "Right-Stick x",
        "Right-Stick y",
    };
}
void ProControllerFromKeyboardTable::set_advanced_mode(bool enabled){
    m_advanced_mode.store(enabled, std::memory_order_relaxed);
    run_on_all_rows([enabled](ProControllerFromKeyboardTableRow& row){
        row.set_advanced_mode(enabled);
        return false;
    });
}


std::unique_ptr<EditableTableRow> ProControllerFromKeyboardTable::make_mapping(
    std::string description,
    KeyboardKey key,
    const ProControllerState& state
){
    return std::make_unique<ProControllerFromKeyboardTableRow>(
        *this,
        m_advanced_mode.load(std::memory_order_relaxed),
        std::move(description),
        key,
        state
    );
}































}
}
