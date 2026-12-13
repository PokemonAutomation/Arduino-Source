/*  Standard Gamepad Input State
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "GamepadInput_State.h"

namespace PokemonAutomation{

namespace{

uint32_t button_bit(GamepadButton button){
    return (uint32_t)1 << (size_t)button;
}

}

GamepadInputState::GamepadInputState()
    : ControllerInputState(ControllerInputType::StandardGamepad)
{}

GamepadInputState& GamepadInputState::operator=(const GamepadInputState& other){
    left_stick = other.left_stick;
    right_stick = other.right_stick;
    m_buttons = other.m_buttons;
    return *this;
}

void GamepadInputState::clear(){
    left_stick = GamepadStickPosition();
    right_stick = GamepadStickPosition();
    m_buttons = 0;
}

bool GamepadInputState::is_neutral() const{
    return left_stick.is_neutral() && right_stick.is_neutral() && m_buttons == 0;
}

bool GamepadInputState::operator==(const ControllerInputState& state) const{
    const auto* other = dynamic_cast<const GamepadInputState*>(&state);
    if (other == nullptr){
        return false;
    }
    return left_stick == other->left_stick
        && right_stick == other->right_stick
        && m_buttons == other->m_buttons;
}

bool GamepadInputState::is_pressed(GamepadButton button) const{
    return (m_buttons & button_bit(button)) != 0;
}

void GamepadInputState::press(GamepadButton button){
    m_buttons |= button_bit(button);
}

void GamepadInputGate::reset(){
    m_armed = false;
}

void GamepadInputGate::filter(GamepadInputState& state, bool has_listeners){
    if (!has_listeners){
        m_armed = false;
    }
    if (!m_armed){
        m_armed = has_listeners && state.is_neutral();
        state.clear();
    }
}

}
