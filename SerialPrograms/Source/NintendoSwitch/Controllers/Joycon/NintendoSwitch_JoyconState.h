/*  Nintendo Switch Joycon State
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_JoyconState_H
#define PokemonAutomation_NintendoSwitch_JoyconState_H

#include "Controllers/Joystick.h"
#include "Controllers/ControllerState.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


class JoyconController;



class JoyconState : public ControllerState{
public:
    using ControllerType = JoyconController;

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
    JoystickPosition joystick;

    //  Combines two states, so that concurrent input sources
    //  (e.g. keyboard and gamepad) don't overwrite each other:
    //  - Buttons: OR. Any input that says pressed means it's pressed.
    //  - Joystick: sum the vectors, keeping the full
    //    representation for intermediates. Clipping the magnitude
    //    to 1.0 happens in execute().
    void operator+=(const JoyconState& x);
};




}
}
#endif
