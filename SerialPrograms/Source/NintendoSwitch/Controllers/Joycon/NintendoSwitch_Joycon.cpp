/*  Nintendo Switch Joycon
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Strings/StringTools.h"
#include "Common/Cpp/Containers/Pimpl.tpp"
#include "ControllerInput/ControllerInput.h"
#include "ControllerInput/Gamepad/GamepadInput_State.h"
#include "ControllerInput/Keyboard/KeyboardInput_State.h"
#include "Controllers/RumbleListener.h"
#include "Controllers/ControllerInputTracker.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch_JoyconState.h"
#include "NintendoSwitch_Joycon.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{

using namespace std::chrono_literals;


const char JoyconController::NAME[] = "Nintendo Switch: Joycon";
const char LeftJoycon::NAME[] = "Nintendo Switch: Left Joycon";
const char RightJoycon::NAME[] = "Nintendo Switch: Right Joycon";



struct JoyconController::Data{
    ListenerSet<RumbleListener> m_rumble_listeners;
    std::map<KeyboardKey, JoyconState> m_keyboard_mapping;
    std::map<GamepadButton, JoyconState> m_gamepad_mapping;
    //  Tracks the live inputs of each source (keyboard, gamepad) so they
    //  can be merged instead of overwriting each other.
    ControllerInputTracker<JoyconState> m_input_tracker;
};



void JoyconController::add_listener(RumbleListener& listener){
    m_data->m_rumble_listeners.add(listener);
}
void JoyconController::remove_listener(RumbleListener& listener){
    m_data->m_rumble_listeners.remove(listener);
}




JoyconController::JoyconController(Logger& logger, ControllerClass controller_class)
    : m_data(CONSTRUCT_TOKEN)
{
    std::vector<std::shared_ptr<EditableTableRow>> keyboard_mapping =
        controller_class == ControllerClass::NintendoSwitch_LeftJoycon
            ? ConsoleSettings::instance().KEYBOARD_MAPPINGS.LEFT_JOYCON3.current_refs()
            : ConsoleSettings::instance().KEYBOARD_MAPPINGS.RIGHT_JOYCON3.current_refs();

    for (const auto& deltas : keyboard_mapping){
        const JoyconFromKeyboardTableRow& row = static_cast<const JoyconFromKeyboardTableRow&>(*deltas);
        m_data->m_keyboard_mapping[row.key] += row.snapshot();
    }

    std::vector<std::shared_ptr<EditableTableRow>> gamepad_mapping =
        controller_class == ControllerClass::NintendoSwitch_LeftJoycon
            ? ConsoleSettings::instance().GAMEPAD_MAPPINGS.LEFT_JOYCON2.current_refs()
            : ConsoleSettings::instance().GAMEPAD_MAPPINGS.RIGHT_JOYCON2.current_refs();

    for (const auto& deltas : gamepad_mapping){
        const JoyconFromGamepadTableRow& row = static_cast<const JoyconFromGamepadTableRow&>(*deltas);
        m_data->m_gamepad_mapping[row.gamepad_button] += row.snapshot();
    }
}
JoyconController::~JoyconController(){
}





bool JoyconController::run_string_command(Milliseconds duration, const std::string& command){
    //  stop
    //  replace
    //  wait
    //  A,B
    //  A,B|JS:+0.5:-0.5

    std::vector<std::string> tokens = StringTools::split(command, "|");
    if (tokens.empty()){
        return false;
    }

    if (tokens[0] == "stop"){
        cancel_all_commands();
        return true;
    }
    if (tokens[0] == "replace"){
        replace_on_next_command();
        return true;
    }
    if (tokens[0] == "wait"){
        issue_nop(nullptr, duration);
        return true;
    }

    JoyconState state;

    for (const std::string& token : tokens){
        if (token.starts_with("JS")){
            std::vector<std::string> args = StringTools::split(token, ":");
            if (args.size() != 3){
                return false;
            }
            state.joystick.x = std::atof(args[1].data());
            state.joystick.y = std::atof(args[2].data());
            continue;
        }
        state.buttons |= string_to_button(token, ",");
    }

    state.execute(nullptr, true, *this, duration);

    return true;
}


void JoyconController::run_controller_input(const ControllerInputState& state){

    const auto execute_state = [this](const JoyconState& controller_state){
        WallClock timestamp;
        if (controller_state.is_neutral()){
            timestamp = current_time();
            cancel_all_commands();
        }else{
            replace_on_next_command();

            timestamp = current_time();
            controller_state.execute(nullptr, false, *this, CONTROLLER_INPUT_TRACKER_EXPIRATION);
        }

        on_command_input(timestamp, controller_state);
    };

    JoyconState input_state;

    switch (state.type()){
    case ControllerInputType::HID_Keyboard:{
        const KeyboardInputState& lstate = static_cast<const KeyboardInputState&>(state);
        const std::map<KeyboardKey, JoyconState>& map = m_data->m_keyboard_mapping;

    //    cout << "keys() = " << lstate.keys().size() << endl;

        for (KeyboardKey key : lstate.keys()){
            auto iter = map.find(key);
            if (iter != map.end()){
                input_state += iter->second;
            }
        }
        break;
    }
    case ControllerInputType::StandardGamepad:{
        const GamepadInputState& gstate = static_cast<const GamepadInputState&>(state);

        bool stick_mapped = false;
        for (const auto& [button, mapping] : m_data->m_gamepad_mapping){
            if (!gstate.is_pressed(button)){
                continue;
            }

            //  The analog stick on the Joycon's side passes through unless a
            //  mapped button is moving the stick.
            if (!mapping.joystick.is_neutral()){
                stick_mapped = true;
            }

            input_state += mapping;
        }

        if (!stick_mapped){
            const GamepadStickPosition& stick =
                controller_class() == ControllerClass::NintendoSwitch_LeftJoycon
                    ? gstate.left_stick
                    : gstate.right_stick;
            input_state.joystick.x = stick.x;
            input_state.joystick.y = stick.y;
        }
        break;
    }
    default:
        return;
    }

    //  Merge this input with the live inputs of the other sources.
    JoyconState combined_state;
    m_data->m_input_tracker.issue_state(combined_state, state.owner(), input_state);

    execute_state(combined_state);
}


void JoyconController::on_rumble(double magnitude){
    m_data->m_rumble_listeners.run_method(&RumbleListener::on_rumble, magnitude);
}






ControllerClass LeftJoycon::controller_class() const noexcept{
    return ControllerClass::NintendoSwitch_LeftJoycon;
}
ControllerClass RightJoycon::controller_class() const noexcept{
    return ControllerClass::NintendoSwitch_RightJoycon;
}





}
}
