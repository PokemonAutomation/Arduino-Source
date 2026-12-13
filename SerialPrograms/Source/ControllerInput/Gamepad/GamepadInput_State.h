/*  Standard Gamepad Input State
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_ControllerInput_Gamepad_GamepadInput_State_H
#define PokemonAutomation_ControllerInput_Gamepad_GamepadInput_State_H

#include <stdint.h>
#include "ControllerInput/ControllerInput.h"
#include "GamepadInput_Buttons.h"

namespace PokemonAutomation{


//  Range is [-1, 1] on each axis. +x is right. +y is up.
struct GamepadStickPosition{
    double x = 0;
    double y = 0;

    bool is_neutral() const{
        return x == 0 && y == 0;
    }
    bool operator==(const GamepadStickPosition&) const = default;
};


class GamepadInputState final : public ControllerInputState{
public:
    GamepadInputState();

    GamepadInputState(const GamepadInputState&) = default;

    GamepadInputState& operator=(const GamepadInputState& other);

    virtual void clear() override;
    virtual bool is_neutral() const override;
    virtual bool operator==(const ControllerInputState& state) const override;

    bool is_pressed(GamepadButton button) const;
    void press(GamepadButton button);

public:
    GamepadStickPosition left_stick;
    GamepadStickPosition right_stick;

private:
    uint32_t m_buttons = 0;
};

class GamepadInputGate{
public:
    void reset();
    void filter(GamepadInputState& state, bool has_listeners);

private:
    bool m_armed = false;
};

}
#endif
