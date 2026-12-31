/*  Nintendo Switch Pro Controller State
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ProControllerState_H
#define PokemonAutomation_NintendoSwitch_ProControllerState_H

#include "Controllers/Joystick.h"
#include "Controllers/ControllerState.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


class ProController;




class ProControllerState : public ControllerState{
public:
    using ControllerType = ProController;

public:
    virtual void clear() override;
    virtual bool operator==(const ControllerState& x) const override;
    virtual bool is_neutral() const override;

    virtual void load_json(const JsonObject& json) override;
    virtual JsonObject to_json() const override;

    virtual void execute(
        Cancellable* scope,
        bool enable_logging,
        AbstractController& controller,
        Milliseconds duration
    ) const override;
    virtual std::string to_cpp(Milliseconds hold, Milliseconds release) const override;

public:
    Button buttons = BUTTON_NONE;
    JoystickPosition dpad = JoystickPosition();
    JoystickPosition left_joystick;
    JoystickPosition right_joystick;

    //  Combines two states, so that concurrent input sources
    //  (e.g. keyboard and gamepad) don't overwrite each other:
    //  - Buttons: OR. Any input that says pressed means it's pressed.
    //  - Joysticks: sum the vectors, then clip the magnitude to 1.0
    //    while keeping the angle constant.
    //  - Dpad: same as the joysticks, but rounded to the nearest
    //    direction based on the final angle. A magnitude less than
    //    0.5 is treated as zero (no Dpad press).
    void operator+=(const ProControllerState& x);
};




}
}
#endif
