/*  Nintendo Switch Controller
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <map>
#include "Common/Cpp/Strings/StringTools.h"
#include "Common/Cpp/Containers/Pimpl.tpp"
#include "ControllerInput/ControllerInput.h"
#include "ControllerInput/Gamepad/GamepadInput_State.h"
#include "ControllerInput/Keyboard/KeyboardInput_State.h"
#include "Controllers/RumbleListener.h"
#include "Controllers/ControllerInputTracker.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
#include "NintendoSwitch_ProControllerState.h"
#include "NintendoSwitch_ProController.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{

using namespace std::chrono_literals;


const char ProController::NAME[] = "Nintendo Switch: Pro Controller";





struct ProController::Data{
    ListenerSet<RumbleListener> m_rumble_listeners;
    std::map<KeyboardKey, ProControllerState> m_keyboard_mapping;
    std::map<GamepadButton, ProControllerState> m_gamepad_mapping;
    //  Tracks the live inputs of each source (keyboard, gamepad) so they
    //  can be merged instead of overwriting each other.
    ControllerInputTracker<ProControllerState> m_input_tracker;
};



void ProController::add_listener(RumbleListener& listener){
    m_data->m_rumble_listeners.add(listener);
}
void ProController::remove_listener(RumbleListener& listener){
    m_data->m_rumble_listeners.remove(listener);
}




ProController::ProController(Logger& logger)
    : m_data(CONSTRUCT_TOKEN)
{
    std::vector<std::shared_ptr<EditableTableRow>> keyboard_mapping =
        ConsoleSettings::instance().KEYBOARD_MAPPINGS.PRO_CONTROLLER3.current_refs();

    for (const auto& deltas : keyboard_mapping){
        const ProControllerFromKeyboardTableRow& row = static_cast<const ProControllerFromKeyboardTableRow&>(*deltas);
        m_data->m_keyboard_mapping[row.key] += row.snapshot();
    }

    std::vector<std::shared_ptr<EditableTableRow>> gamepad_mapping =
        ConsoleSettings::instance().GAMEPAD_MAPPINGS.PRO_CONTROLLER2.current_refs();

    for (const auto& deltas : gamepad_mapping){
        const ProControllerFromGamepadTableRow& row = static_cast<const ProControllerFromGamepadTableRow&>(*deltas);
        m_data->m_gamepad_mapping[row.gamepad_button] += row.snapshot();
    }
}
ProController::~ProController(){
}

ControllerClass ProController::controller_class() const noexcept{
    return ControllerClass::NintendoSwitch_ProController;
}





namespace{

//  One bit per D-pad direction, so "Up,Right" is DPAD_BIT_UP | DPAD_BIT_RIGHT.
constexpr uint32_t DPAD_BIT_UP     = 1 << 0;
constexpr uint32_t DPAD_BIT_RIGHT  = 1 << 1;
constexpr uint32_t DPAD_BIT_DOWN   = 1 << 2;
constexpr uint32_t DPAD_BIT_LEFT   = 1 << 3;

//  Map directional text commands to D-pad direction bits.
const std::map<std::string, uint32_t> DPAD_COMMAND_NAMES{
    {"Up",      DPAD_BIT_UP},
    {"Right",   DPAD_BIT_RIGHT},
    {"Down",    DPAD_BIT_DOWN},
    {"Left",    DPAD_BIT_LEFT},
};

//  Map D-pad direction bits to enum DPAD_UP_RIGHT, diagonals included.
//  Invalid D-pad combinations, like Up and Down, are not in the map.
const std::map<uint32_t, DpadPosition> DPAD_POSITIONS{
    {DPAD_BIT_UP,                     DPAD_UP},
    {DPAD_BIT_UP | DPAD_BIT_RIGHT,    DPAD_UP_RIGHT},
    {DPAD_BIT_RIGHT,                  DPAD_RIGHT},
    {DPAD_BIT_DOWN | DPAD_BIT_RIGHT,  DPAD_DOWN_RIGHT},
    {DPAD_BIT_DOWN,                   DPAD_DOWN},
    {DPAD_BIT_DOWN | DPAD_BIT_LEFT,   DPAD_DOWN_LEFT},
    {DPAD_BIT_LEFT,                   DPAD_LEFT},
    {DPAD_BIT_UP | DPAD_BIT_LEFT,     DPAD_UP_LEFT},
};

}

bool ProController::run_string_command(Milliseconds duration, const std::string& command){
    //  stop
    //  replace
    //  wait
    //  A,B
    //  A,B|JSL:+0.5:-0.5
    //  A,Down              (button A with D-pad down)
    //  Up,Right            (diagonal direction up-right on the D-pad)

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

    ProControllerState state;
    uint32_t dpad_directions = 0;

    for (const std::string& token : tokens){
        if (token.starts_with("JSL")){
            std::vector<std::string> args = StringTools::split(token, ":");
            if (args.size() != 3){
                return false;
            }
            state.left_joystick.x = std::atof(args[1].data());
            state.left_joystick.y = std::atof(args[2].data());
            continue;
        }
        if (token.starts_with("JSR")){
            std::vector<std::string> args = StringTools::split(token, ":");
            if (args.size() != 3){
                return false;
            }
            state.right_joystick.x = std::atof(args[1].data());
            state.right_joystick.y = std::atof(args[2].data());
            continue;
        }
        //  The buttons to hold, e.g. "A,B,Down"
        for (const std::string& name : StringTools::split(token, ",")){
            auto dpad_iter = DPAD_COMMAND_NAMES.find(name);
            if (dpad_iter == DPAD_COMMAND_NAMES.end()){
                state.buttons |= string_to_button(name, ",");
                continue;
            }
            dpad_directions |= dpad_iter->second;
        }
    }

    //  Combine the D-pad directions, e.g. "Up,Right" is DPAD_UP_RIGHT.
    if (dpad_directions != 0){
        auto position_iter = DPAD_POSITIONS.find(dpad_directions);
        if (position_iter == DPAD_POSITIONS.end()){
            return false;   //  invalid DPAD button combination
        }
        state.dpad = dpad_to_joystick(position_iter->second);
    }

    state.execute(nullptr, true, *this, duration);

    return true;
}



void ProController::run_controller_input(const ControllerInputState& state){
//    cout << "run_controller_input()" << endl;

    const auto execute_state = [this](const ProControllerState& controller_state){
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

    ProControllerState input_state;

    switch (state.type()){
    case ControllerInputType::HID_Keyboard:{
        const KeyboardInputState& keyboard_state = static_cast<const KeyboardInputState&>(state);
        const std::map<KeyboardKey, ProControllerState>& map = m_data->m_keyboard_mapping;

    //    cout << "keys() = " << lstate.keys().size() << endl;

        for (KeyboardKey key : keyboard_state.keys()){
            auto iter = map.find(key);
            if (iter != map.end()){
                input_state += iter->second;
            }
        }
        break;
    }
    case ControllerInputType::StandardGamepad:{
        const GamepadInputState& gamepad_state = static_cast<const GamepadInputState&>(state);

        bool left_mapped = false;
        bool right_mapped = false;
        for (const auto& [button, mapping] : m_data->m_gamepad_mapping){
            if (!gamepad_state.is_pressed(button)){
                continue;
            }

            //  Analog sticks pass through unless a mapped button is moving that stick.
            if (!mapping.left_joystick.is_neutral()){
                left_mapped = true;
            }
            if (!mapping.right_joystick.is_neutral()){
                right_mapped = true;
            }

            input_state += mapping;
        }

        if (!left_mapped){
            input_state.left_joystick.x = gamepad_state.left_stick.x;
            input_state.left_joystick.y = gamepad_state.left_stick.y;
        }
        if (!right_mapped){
            input_state.right_joystick.x = gamepad_state.right_stick.x;
            input_state.right_joystick.y = gamepad_state.right_stick.y;
        }
        break;
    }
    default:
        return;
    }

    //  Merge this input with the live inputs of the other sources.
    ProControllerState combined_state;
    m_data->m_input_tracker.issue_state(combined_state, state.owner(), input_state);

    execute_state(combined_state);
}


void ProController::on_rumble(double magnitude){
    m_data->m_rumble_listeners.run_method(&RumbleListener::on_rumble, magnitude);
}





}
}
