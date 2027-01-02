/*  PABotBase2: Joy-Con (Nintendo Switch 2)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch2_PABotBase2_Joycon_H
#define PokemonAutomation_NintendoSwitch2_PABotBase2_Joycon_H

#include "Common/PABotBase2/Controllers/PABotBase2_Controller_NS2_OemController.h"
#include "Controllers/JoystickTools.h"
#include "NintendoSwitch/Controllers/Joycon/NintendoSwitch_Joycon.h"
#include "NintendoSwitch2_PABotBase2_OemController.h"

namespace PokemonAutomation{
namespace NintendoSwitch2{


//  The Joy-Con 2's native reports carry the same 12-bit stick packing
//  as the Pro Controller 2's (0x09); the motion payload is not
//  populated yet and the firmware zero-fills the rest of the state.
//
//  The thresholds are measured on a Switch 2 (system version 23.0.1) in
//  the joystick calibration screen, with the firmware's centered
//  calibration (0x800 +/- 0x7FF on both axes). The stick leaves neutral
//  at 227 from center and is fully tilted at 1740. These are the same as
//  the Pro Controller 2's because the firmware gives the Joy-Cons the
//  same stick parameters.
static constexpr double JOYSTICK_MIN_THRESHOLD = 1821. / 2048.;  //  2048 - 227
static constexpr double JOYSTICK_MAX_THRESHOLD = 308. / 2048.;   //  2048 - 1740


//  The shared Joy-Con 2 controller object: the S1 Joycon context API
//  (buttons, sticks, mash) forwards into the scheduler and the
//  scheduled state leaves as the Joy-Con 2's native report. The gyro
//  API is omitted as in the Pro Controller 2 (it is being revamped);
//  the calls wait out their duration and do nothing else.
class PABotBase2_JoyconBase :
    public NintendoSwitch::JoyconController,
    public PABotBase2_OemController
{
public:
    PABotBase2_JoyconBase(
        Logger& logger,
        PABotBase2::Connection& connection,
        ControllerType controller_type,
        ControllerClass controller_class
    )
        : NintendoSwitch::JoyconController(logger, controller_class)
        , PABotBase2_OemController(
            logger, AbstractController::logging_throttler(),
            connection, controller_type,
            nullptr
        )
    {}
    ~PABotBase2_JoyconBase(){
        PABotBase2_OemController::stop();
    }

    virtual Logger& logger() override{
        return m_logger;
    }
    virtual bool is_ready() const override{
        return PABotBase2_Controller::is_ready();
    }
    virtual ControllerPlayerNumber get_player_number(Cancellable& cancellable) override{
        return PABotBase2_OemController::get_player_number(cancellable);
    }
    virtual ControllerPerformanceClass performance_class() const override{
        return m_performance_class;
    }
    virtual Milliseconds ticksize() const override{
        return m_ticksize;
    }
    virtual Milliseconds cooldown() const override{
        return m_cooldown;
    }
    virtual Milliseconds timing_variation() const override{
        return m_timing_variation;
    }
    virtual bool atomic_multibutton() const override{
        return true;
    }
    virtual void cancel_all_commands() override{
        return PABotBase2_Controller::cancel_all_commands();
    }
    virtual void replace_on_next_command() override{
        PABotBase2_Controller::replace_on_next_command();
    }
    virtual bool cancel_all_and_wait(Milliseconds timeout) override{
        return PABotBase2_Controller::cancel_all_and_wait(timeout);
    }
    virtual void wait_for_all(Cancellable* cancellable) override{
        PABotBase2_Controller::wait_for_all(cancellable);
    }
    virtual void issue_barrier(Cancellable* cancellable) override{
        ControllerWithScheduler::issue_barrier(cancellable);
    }
    virtual void issue_nop(Cancellable* cancellable, Milliseconds duration) override{
        ControllerWithScheduler::issue_nop(cancellable, duration);
    }

    //  The context API forwards into the scheduler; the scheduled
    //  state leaves as the native report in execute_state(). The
    //  side-specific commands (issue_joystick and
    //  issue_full_controller_state) are implemented by the
    //  left/right child classes.
    virtual void issue_buttons(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        NintendoSwitch::Button button
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_buttons(cancellable, delay, hold, cooldown, button);
    }
    //  The gyro API is being revamped; the Joycon context's NOP
    //  default (as in the Pro Controller) covers it.
    virtual void issue_mash_button(
        Cancellable* cancellable,
        NintendoSwitch::Button button, Milliseconds duration,
        Milliseconds delay,
        Milliseconds hold,
        Milliseconds cooldown
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_mash_button(cancellable, duration, button, delay, hold, cooldown);
    }

protected:
    //  The side-specific differences: which buttons map where and
    //  which stick carries the joystick.
    virtual void populate_report(
        NintendoSwitch::SwitchControllerState& controller_state,
        uint8_t buttons[2],
        JoystickPosition& stick
    ) = 0;

    //  The side-specific native report: 0x07 on the left, 0x08 on the
    //  right.
    virtual void issue_native_report(
        Cancellable* cancellable,
        WallDuration duration,
        const uint8_t buttons[2],
        const uint8_t stick[3]
    ) = 0;

private:
    virtual void execute_state(
        Cancellable* cancellable,
        const SuperscalarScheduler::ScheduleEntry& entry
    ) override{
        using namespace NintendoSwitch;

        SwitchControllerState controller_state;
        for (auto& item : entry.state){
            static_cast<const SwitchCommand&>(*item).apply(controller_state);
        }

        uint8_t buttons[2]{};
        JoystickPosition stick{};
        populate_report(controller_state, buttons, stick);

        //  The 12-bit stick packing, as in the Pro Controller 2.
        JoystickPosition mapped = JoystickTools::map_to_range(
            JOYSTICK_MIN_THRESHOLD,
            JOYSTICK_MAX_THRESHOLD,
            stick
        );
        uint16_t wx = JoystickTools::linear_float_to_u12(mapped.x);
        uint16_t wy = JoystickTools::linear_float_to_u12(mapped.y);
        const uint8_t stick_bytes[3] = {
            (uint8_t)wx,
            (uint8_t)(wx >> 8 | wy << 4),
            (uint8_t)(wy >> 4)
        };

        issue_native_report(cancellable, entry.duration, buttons, stick_bytes);
    }
};

class PABotBase2_LeftJoycon final : public PABotBase2_JoyconBase{
public:
    PABotBase2_LeftJoycon(
        Logger& logger,
        PABotBase2::Connection& connection,
        ControllerType controller_type
    )
        : PABotBase2_JoyconBase(
            logger, connection, controller_type,
            ControllerClass::NintendoSwitch_LeftJoycon
        )
    {}

    virtual ControllerClass controller_class() const noexcept override{
        return ControllerClass::NintendoSwitch_LeftJoycon;
    }

protected:
    virtual void issue_joystick(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        const JoystickPosition& position
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_left_joystick(cancellable, delay, hold, cooldown, position);
    }
    virtual void issue_full_controller_state(
        Cancellable* cancellable,
        bool enable_logging,
        Milliseconds duration,
        NintendoSwitch::Button button,
        const JoystickPosition& joystick
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_full_controller_state(
            cancellable,
            enable_logging,
            duration,
            button,
            NintendoSwitch::DPAD_NONE,
            joystick,
            {0, 0}
        );
    }

    //  Report 0x07's button bytes, MSB -> LSB per byte:
    //
    //      byte0: Lstickclick Minus ZL L | Up Left Right Down
    //      byte1: SL SR | - - - - - | Capture
    virtual void populate_report(
        NintendoSwitch::SwitchControllerState& controller_state,
        uint8_t buttons[2],
        JoystickPosition& stick
    ) override{
        using namespace NintendoSwitch;

        if (controller_state.buttons & BUTTON_DOWN){    buttons[0] |= 1 << 0; }
        if (controller_state.buttons & BUTTON_RIGHT){   buttons[0] |= 1 << 1; }
        if (controller_state.buttons & BUTTON_LEFT){    buttons[0] |= 1 << 2; }
        if (controller_state.buttons & BUTTON_UP){      buttons[0] |= 1 << 3; }
        if (controller_state.buttons & BUTTON_L){       buttons[0] |= 1 << 4; }
        if (controller_state.buttons & BUTTON_ZL){      buttons[0] |= 1 << 5; }
        if (controller_state.buttons & BUTTON_MINUS){   buttons[0] |= 1 << 6; }
        if (controller_state.buttons & BUTTON_LCLICK){  buttons[0] |= 1 << 7; }
        if (controller_state.buttons & BUTTON_LEFT_SL){ buttons[1] |= 1 << 7; }
        if (controller_state.buttons & BUTTON_LEFT_SR){ buttons[1] |= 1 << 6; }
        if (controller_state.buttons & BUTTON_CAPTURE){ buttons[1] |= 1 << 0; }

        stick = controller_state.left_joystick;
    }

    virtual void issue_native_report(
        Cancellable* cancellable,
        WallDuration duration,
        const uint8_t buttons[2],
        const uint8_t stick[3]
    ) override{
        //  No throttling or timing adjustments here - the
        //  microcontroller does that. Split the state into 65535
        //  millisecond chunks.
        Milliseconds time_left = std::chrono::duration_cast<Milliseconds>(duration);

        PABotBase2::Message_Command_NS2_OemController_Buttons0x07 request;
        request.message_bytes = sizeof(request);
        request.opcode = PABB2_MESSAGE_CMD_NS2_OEM_CONTROLLER_BUTTONS_0X07;
        request.buttons.buttons[0] = buttons[0];
        request.buttons.buttons[1] = buttons[1];
        //  The report's fixed tag byte at 0x04 (documented always
        //  0x07). The request is a POD local, so leaving it unset
        //  ships garbage in every button command.
        request.buttons.unknown_0x04 = 0x07;
        request.buttons.stick[0] = stick[0];
        request.buttons.stick[1] = stick[1];
        request.buttons.stick[2] = stick[2];

        while (time_left > Milliseconds::zero()){
            Milliseconds current = std::min(time_left, Milliseconds(65535));
            request.milliseconds = (uint16_t)current.count();
            m_connection.device().command_queue().send_command(cancellable, request);
            time_left -= current;
        }
    }
};

class PABotBase2_RightJoycon final : public PABotBase2_JoyconBase{
public:
    PABotBase2_RightJoycon(
        Logger& logger,
        PABotBase2::Connection& connection,
        ControllerType controller_type
    )
        : PABotBase2_JoyconBase(
            logger, connection, controller_type,
            ControllerClass::NintendoSwitch_RightJoycon
        )
    {}

    virtual ControllerClass controller_class() const noexcept override{
        return ControllerClass::NintendoSwitch_RightJoycon;
    }

protected:
    virtual void issue_joystick(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        const JoystickPosition& position
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_right_joystick(cancellable, delay, hold, cooldown, position);
    }
    virtual void issue_full_controller_state(
        Cancellable* cancellable,
        bool enable_logging,
        Milliseconds duration,
        NintendoSwitch::Button button,
        const JoystickPosition& joystick
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_full_controller_state(
            cancellable,
            enable_logging,
            duration,
            button,
            NintendoSwitch::DPAD_NONE,
            {0, 0},
            joystick
        );
    }

    //  Report 0x08's button bytes, MSB -> LSB per byte:
    //
    //      byte0: Rstickclick Plus ZR R | X Y A B
    //      byte1: SL SR | - C | - - - | Home
    //
    //  (The right Joy-Con 2 has no d-pad and no capture; its face
    //  buttons, ZR and R sit where the Pro controller's do.)
    virtual void populate_report(
        NintendoSwitch::SwitchControllerState& controller_state,
        uint8_t buttons[2],
        JoystickPosition& stick
    ) override{
        using namespace NintendoSwitch;

        if (controller_state.buttons & BUTTON_RCLICK){    buttons[0] |= 1 << 7; }
        if (controller_state.buttons & BUTTON_PLUS){     buttons[0] |= 1 << 6; }
        if (controller_state.buttons & BUTTON_ZR){       buttons[0] |= 1 << 5; }
        if (controller_state.buttons & BUTTON_R){        buttons[0] |= 1 << 4; }
        if (controller_state.buttons & BUTTON_X){        buttons[0] |= 1 << 3; }
        if (controller_state.buttons & BUTTON_Y){        buttons[0] |= 1 << 2; }
        if (controller_state.buttons & BUTTON_A){        buttons[0] |= 1 << 1; }
        if (controller_state.buttons & BUTTON_B){        buttons[0] |= 1 << 0; }
        if (controller_state.buttons & BUTTON_RIGHT_SL){ buttons[1] |= 1 << 7; }
        if (controller_state.buttons & BUTTON_RIGHT_SR){ buttons[1] |= 1 << 6; }
        if (controller_state.buttons & BUTTON_C){        buttons[1] |= 1 << 4; }
        if (controller_state.buttons & BUTTON_HOME){     buttons[1] |= 1 << 0; }

        stick = controller_state.right_joystick;
    }

    virtual void issue_native_report(
        Cancellable* cancellable,
        WallDuration duration,
        const uint8_t buttons[2],
        const uint8_t stick[3]
    ) override{
        //  No throttling or timing adjustments here - the
        //  microcontroller does that. Split the state into 65535
        //  millisecond chunks.
        Milliseconds time_left = std::chrono::duration_cast<Milliseconds>(duration);

        PABotBase2::Message_Command_NS2_OemController_Buttons0x08 request;
        request.message_bytes = sizeof(request);
        request.opcode = PABB2_MESSAGE_CMD_NS2_OEM_CONTROLLER_BUTTONS_0X08;
        request.buttons.buttons[0] = buttons[0];
        request.buttons.buttons[1] = buttons[1];
        //  The report's fixed tag byte at 0x04 (documented always
        //  0x07). The request is a POD local, so leaving it unset
        //  ships garbage in every button command.
        request.buttons.unknown_0x04 = 0x07;
        request.buttons.stick[0] = stick[0];
        request.buttons.stick[1] = stick[1];
        request.buttons.stick[2] = stick[2];

        while (time_left > Milliseconds::zero()){
            Milliseconds current = std::min(time_left, Milliseconds(65535));
            request.milliseconds = (uint16_t)current.count();
            m_connection.device().command_queue().send_command(cancellable, request);
            time_left -= current;
        }
    }
};


}
}

#endif