/*  Nintendo Switch Joycon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_Joycon_H
#define PokemonAutomation_NintendoSwitch_Joycon_H

#include "Common/Cpp/Containers/Pimpl.h"
#include "Controllers/Joystick.h"
#include "Controllers/ControllerTypes.h"
#include "Controllers/Controller.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"

namespace PokemonAutomation{

struct RumbleListener;

namespace NintendoSwitch{


class JoyconController;
using JoyconContext = ControllerContext<JoyconController>;



static constexpr Button VALID_LEFT_JOYCON_BUTTONS =
    BUTTON_DOWN |
    BUTTON_UP |
    BUTTON_RIGHT |
    BUTTON_LEFT |
    BUTTON_LEFT_SR |
    BUTTON_LEFT_SL |
    BUTTON_L |
    BUTTON_ZL |
    BUTTON_MINUS |
    BUTTON_LCLICK |
    BUTTON_CAPTURE;

static constexpr Button VALID_RIGHT_JOYCON_BUTTONS =
    BUTTON_Y |
    BUTTON_X |
    BUTTON_B |
    BUTTON_A |
    BUTTON_RIGHT_SR |
    BUTTON_RIGHT_SL |
    BUTTON_R |
    BUTTON_ZR |
    BUTTON_PLUS |
    BUTTON_RCLICK |
    BUTTON_HOME |
    BUTTON_C;





class JoyconController : public AbstractController{
public:
    using ContextType = JoyconContext;

    void add_listener(RumbleListener& listener);
    void remove_listener(RumbleListener& listener);


public:
    JoyconController(Logger& logger, ControllerClass controller_class);
    virtual ~JoyconController();


public:
    static const char NAME[];
    virtual const char* name() override{
        return NAME;
    };

    virtual ControllerPlayerNumber get_player_number(Cancellable& cancellable){
        return ControllerPlayerNumber::UNKNOWN;
    }


public:
    //  Press all the buttons set in the bitfield simultaneously.
    //  This command will wait until all the selected buttons are ready to
    //  ensure that they are all dispatched simultaneously.
    virtual void issue_buttons(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        Button button
    ) = 0;

    virtual void issue_joystick(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        const JoystickPosition& position
    ) = 0;

    //  Gyro: Accelerometer (experimental - API subject to change).
    //  The API is being revamped; as in the Pro Controller the calls
    //  wait out their duration and do nothing else by default.
    virtual void issue_gyro_accel_x(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ){
        issue_nop(cancellable, delay);
    }
    virtual void issue_gyro_accel_y(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ){
        issue_nop(cancellable, delay);
    }
    virtual void issue_gyro_accel_z(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ){
        issue_nop(cancellable, delay);
    }
    virtual void issue_gyro_rotate_x(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ){
        issue_nop(cancellable, delay);
    }
    virtual void issue_gyro_rotate_y(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ){
        issue_nop(cancellable, delay);
    }
    virtual void issue_gyro_rotate_z(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ){
        issue_nop(cancellable, delay);
    }

    //
    //  Press all the following buttons/joysticks simultaneously for the
    //  specified duration. No wait is added at the end. Thus you can issue
    //  these back-to-back to simulate buttons being pressed and released
    //  concurrently with other buttons being held down the whole time.
    //
    //  This command will wait until the controller is fully idle (including
    //  cooldowns) before it starts. This ensures that everything is issued
    //  simultaneously. In other words, there is an implied call to
    //  "issue_barrier()" before executing the state.
    //
    //  The sole purpose of this function is for keyboard commands.
    //  For programs, it is easier to use the individual button/joystick
    //  functions above.
    //
    //  If we need to support new Switch controller functionality
    //  (such as Joycon gyro or new stuff in Switch 2), we can simply add
    //  overloads to this and gate them behind features.
    //
    virtual void issue_full_controller_state(
        Cancellable* cancellable,
        bool enable_logging,
        Milliseconds duration,
        Button button,
        const JoystickPosition& joystick
    ) = 0;


public:
    //
    //  High speed Macros
    //
    //  Be mindful when calling these mashing functions on a tick imprecise
    //  controller. You can guarantee that some (most) of them will be dropped.
    //
    //  Even if you are on a tick-precise controller, it is not advised to call
    //  these if you are micromanaging with tick-level granularity. The exact
    //  timing characteristics and button selection is not specified and may be
    //  context and implementation-dependent.
    //

    //  Mash a button as quickly as possible.
    virtual void issue_mash_button(
        Cancellable* cancellable,
        Button button,
        Milliseconds duration,
        Milliseconds delay = Milliseconds(64),
        Milliseconds hold = Milliseconds(40),
        Milliseconds cooldown = Milliseconds(24)
    ) = 0;


public:
    //  External Inputs

    //  stop
    //  replace
    //  wait
    //  A,B
    //  JS:+0.5:-0.5
    //  A,B|JL:+0.5:-0.5
    virtual bool run_string_command(Milliseconds duration, const std::string& command) override;

    virtual void run_controller_input(const ControllerInputState& state) override;


protected:
    //  Console -> Controller

    void on_rumble(double magnitude);


private:
    struct Data;
    Pimpl<Data> m_data;
};



class LeftJoycon : public JoyconController{
public:
    using JoyconController::JoyconController;

    static const char NAME[];
    virtual const char* name() override{
        return NAME;
    };
    virtual ControllerClass controller_class() const noexcept override;
};
class RightJoycon : public JoyconController{
public:
    using JoyconController::JoyconController;

    static const char NAME[];
    virtual const char* name() override{
        return NAME;
    };
    virtual ControllerClass controller_class() const noexcept override;
};




}
}
#endif
