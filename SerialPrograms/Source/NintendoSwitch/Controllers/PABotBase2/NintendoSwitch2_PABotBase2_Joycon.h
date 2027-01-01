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
//  The thresholds are the S1 Joy-Con's until a genuine Joy-Con 2
//  dump says otherwise.
static constexpr double JOYSTICK_MIN_THRESHOLD = 1874. / 2048.;  //  1874
static constexpr double JOYSTICK_MAX_THRESHOLD = 260. / 2048.;   //  260


//  The Joy-Con 2's controller object: the S1 Joycon context API
//  (buttons, sticks, gyro, mash) forwards into the scheduler and the
//  scheduled state leaves as the Joy-Con 2's native report (0x07 on
//  the left, 0x08 on the right). The gyro payload is not populated
//  yet.
class PABotBase2_LeftJoycon final :
    public NintendoSwitch::LeftJoycon,
    public PABotBase2_OemController
{
public:
    PABotBase2_LeftJoycon(
        Logger& logger,
        PABotBase2::Connection& connection,
        ControllerType controller_type
    )
        : NintendoSwitch::LeftJoycon(logger, ControllerClass::NintendoSwitch_LeftJoycon)
        , PABotBase2_OemController(
            logger, AbstractController::logging_throttler(),
            connection, controller_type,
            nullptr
        )
    {}
    ~PABotBase2_LeftJoycon(){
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
    //  state leaves as the native report in execute_state().
    virtual void issue_buttons(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        NintendoSwitch::Button button
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_buttons(cancellable, delay, hold, cooldown, button);
    }
    virtual void issue_joystick(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        const JoystickPosition& position
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_left_joystick(cancellable, delay, hold, cooldown, position);
    }
    virtual void issue_gyro_accel_x(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_accel_x(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_accel_y(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_accel_y(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_accel_z(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_accel_z(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_rotate_x(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_rotate_x(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_rotate_y(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_rotate_y(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_rotate_z(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_rotate_z(cancellable, delay, hold, cooldown, value);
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
    virtual void issue_mash_button(
        Cancellable* cancellable,
        NintendoSwitch::Button button, Milliseconds duration,
        Milliseconds delay,
        Milliseconds hold,
        Milliseconds cooldown
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_mash_button(cancellable, duration, button, delay, hold, cooldown);
    }

private:
    //  Report 0x07's button bytes, MSB -> LSB per byte:
    //
    //      byte0: Lstickclick Minus ZL L | Up Left Right Down
    //      byte1: SL SR | - - - - - | Capture
    //
    //  The Joy-Con 2 has no stick click, minus or ZL.
    virtual void execute_state(
        Cancellable* cancellable,
        const SuperscalarScheduler::ScheduleEntry& entry
    ) override{
        using namespace NintendoSwitch;

        SwitchControllerState controller_state;
        for (auto& item : entry.state){
            static_cast<const SwitchCommand&>(*item).apply(controller_state);
        }

        OemController_State0x07_Buttons buttons{};

        if (controller_state.buttons & BUTTON_DOWN){    buttons.buttons[0] |= 1 << 0; }
        if (controller_state.buttons & BUTTON_RIGHT){   buttons.buttons[0] |= 1 << 1; }
        if (controller_state.buttons & BUTTON_LEFT){    buttons.buttons[0] |= 1 << 2; }
        if (controller_state.buttons & BUTTON_UP){      buttons.buttons[0] |= 1 << 3; }
        if (controller_state.buttons & BUTTON_L){       buttons.buttons[0] |= 1 << 4; }
        if (controller_state.buttons & BUTTON_LEFT_SL){ buttons.buttons[1] |= 1 << 7; }
        if (controller_state.buttons & BUTTON_LEFT_SR){ buttons.buttons[1] |= 1 << 6; }
        if (controller_state.buttons & BUTTON_CAPTURE){ buttons.buttons[1] |= 1 << 0; }

        //  Left Stick
        JoystickPosition left_stick = JoystickTools::map_to_range(
            JOYSTICK_MIN_THRESHOLD,
            JOYSTICK_MAX_THRESHOLD,
            controller_state.left_joystick
        );
        uint16_t wx = JoystickTools::linear_float_to_u12(left_stick.x);
        uint16_t wy = JoystickTools::linear_float_to_u12(left_stick.y);
        buttons.stick[0] = (uint8_t)wx;
        buttons.stick[1] = (uint8_t)(wx >> 8 | wy << 4);
        buttons.stick[2] = (uint8_t)(wy >> 4);

        issue_report(cancellable, entry.duration, buttons);
    }

    void issue_report(
        Cancellable* cancellable,
        WallDuration duration,
        const OemController_State0x07_Buttons& buttons
    ){
        //  No throttling or timing adjustments here - the
        //  microcontroller does that. Split the state into 65535
        //  millisecond chunks.
        Milliseconds time_left = std::chrono::duration_cast<Milliseconds>(duration);

        PABotBase2::Message_Command_NS2_OemController_Buttons0x07 request;
        request.message_bytes = sizeof(request);
        request.opcode = PABB2_MESSAGE_CMD_NS2_OEM_CONTROLLER_BUTTONS_0X07;
        request.buttons = buttons;

        while (time_left > Milliseconds::zero()){
            Milliseconds current = std::min(time_left, Milliseconds(65535));
            request.milliseconds = (uint16_t)current.count();
            m_connection.device().command_queue().send_command(cancellable, request);
            time_left -= current;
        }
    }
};

class PABotBase2_RightJoycon final :
    public NintendoSwitch::RightJoycon,
    public PABotBase2_OemController
{
public:
    PABotBase2_RightJoycon(
        Logger& logger,
        PABotBase2::Connection& connection,
        ControllerType controller_type
    )
        : NintendoSwitch::RightJoycon(logger, ControllerClass::NintendoSwitch_RightJoycon)
        , PABotBase2_OemController(
            logger, AbstractController::logging_throttler(),
            connection, controller_type,
            nullptr
        )
    {}
    ~PABotBase2_RightJoycon(){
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
    //  state leaves as the native report in execute_state().
    virtual void issue_buttons(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        NintendoSwitch::Button button
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_buttons(cancellable, delay, hold, cooldown, button);
    }
    virtual void issue_joystick(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        const JoystickPosition& position
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_right_joystick(cancellable, delay, hold, cooldown, position);
    }
    virtual void issue_gyro_accel_x(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_accel_x(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_accel_y(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_accel_y(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_accel_z(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_accel_z(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_rotate_x(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_rotate_x(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_rotate_y(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_rotate_y(cancellable, delay, hold, cooldown, value);
    }
    virtual void issue_gyro_rotate_z(
        Cancellable* cancellable,
        Milliseconds delay, Milliseconds hold, Milliseconds cooldown,
        int16_t value
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_gyro_rotate_z(cancellable, delay, hold, cooldown, value);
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
    virtual void issue_mash_button(
        Cancellable* cancellable,
        NintendoSwitch::Button button, Milliseconds duration,
        Milliseconds delay,
        Milliseconds hold,
        Milliseconds cooldown
    ) override{
        NintendoSwitch::ControllerWithScheduler::issue_mash_button(cancellable, duration, button, delay, hold, cooldown);
    }

private:
    //  Report 0x08 mirrors 0x07 with the right-side buttons.
    virtual void execute_state(
        Cancellable* cancellable,
        const SuperscalarScheduler::ScheduleEntry& entry
    ) override{
        using namespace NintendoSwitch;

        SwitchControllerState controller_state;
        for (auto& item : entry.state){
            static_cast<const SwitchCommand&>(*item).apply(controller_state);
        }

        OemController_State0x08_Buttons buttons{};

        if (controller_state.buttons & BUTTON_DOWN){    buttons.buttons[0] |= 1 << 0; }
        if (controller_state.buttons & BUTTON_RIGHT){   buttons.buttons[0] |= 1 << 1; }
        if (controller_state.buttons & BUTTON_LEFT){    buttons.buttons[0] |= 1 << 2; }
        if (controller_state.buttons & BUTTON_UP){      buttons.buttons[0] |= 1 << 3; }
        if (controller_state.buttons & BUTTON_R){       buttons.buttons[0] |= 1 << 4; }
        if (controller_state.buttons & BUTTON_RIGHT_SL){ buttons.buttons[1] |= 1 << 7; }
        if (controller_state.buttons & BUTTON_RIGHT_SR){ buttons.buttons[1] |= 1 << 6; }
        if (controller_state.buttons & BUTTON_CAPTURE){ buttons.buttons[1] |= 1 << 0; }

        //  Right Stick
        JoystickPosition right_stick = JoystickTools::map_to_range(
            JOYSTICK_MIN_THRESHOLD,
            JOYSTICK_MAX_THRESHOLD,
            controller_state.right_joystick
        );
        uint16_t wx = JoystickTools::linear_float_to_u12(right_stick.x);
        uint16_t wy = JoystickTools::linear_float_to_u12(right_stick.y);
        buttons.stick[0] = (uint8_t)wx;
        buttons.stick[1] = (uint8_t)(wx >> 8 | wy << 4);
        buttons.stick[2] = (uint8_t)(wy >> 4);

        issue_report(cancellable, entry.duration, buttons);
    }

    void issue_report(
        Cancellable* cancellable,
        WallDuration duration,
        const OemController_State0x08_Buttons& buttons
    ){
        //  No throttling or timing adjustments here - the
        //  microcontroller does that. Split the state into 65535
        //  millisecond chunks.
        Milliseconds time_left = std::chrono::duration_cast<Milliseconds>(duration);

        PABotBase2::Message_Command_NS2_OemController_Buttons0x08 request;
        request.message_bytes = sizeof(request);
        request.opcode = PABB2_MESSAGE_CMD_NS2_OEM_CONTROLLER_BUTTONS_0X08;
        request.buttons = buttons;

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