/*  HID Keyboard
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Containers/Pimpl.tpp"
#include "ControllerInput/ControllerInput.h"
#include "ControllerInput/Keyboard/KeyboardInput_State.h"
#ifdef QT_CORE_LIB
#include "ControllerInput/Keyboard/KeyboardInput_KeyMappings.h"
#endif
#include "Controllers/ControllerState.h"
#include "StandardHid_Keyboard.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace StandardHid{

using namespace std::chrono_literals;


const char Keyboard::NAME[] = "HID: Keyboard";




class KeyboardState : public ControllerState{
public:
    //  Combines two states, so that concurrent input sources
    //  (e.g. keyboard and mapped gamepad) don't overwrite each other.
    //  A keyboard state is a set of pressed keys (the "button" rule):
    //  any input that says a key is pressed means it's pressed.
    //  There are no vectors involved, so there is nothing to clip
    //  or round.
    void operator+=(const KeyboardState& x){
        for (KeyboardKey key : x.keys){
            keys.insert(key);
        }
    }

    virtual void clear() override{
        keys.clear();
    }
    virtual bool operator==(const ControllerState& x) const override{
        if (typeid(*this) != typeid(x)){
            return false;
        }

        const KeyboardState& r = static_cast<const KeyboardState&>(x);
        if (keys.size() != r.keys.size()){
            return false;
        }

        auto iter0 = keys.begin();
        auto iter1 = r.keys.begin();
        for (; iter0 != keys.end(); ++iter0, ++iter1){
            if (*iter0 != *iter1){
                return false;
            }
        }

        return true;
    }
    virtual bool is_neutral() const override{
        return keys.empty();
    }

public:
    std::set<KeyboardKey> keys;
};






#if 0
void log_qtkey(Logger& logger, const QtKeyMap::QtKey& qtkey){
    std::stringstream ss;
    ss << "Pressed key " << QTKEY_TO_STRING().at(qtkey.key);
    if (qtkey.keypad){
        ss << " (keypad)";
    }else{
        ss << " (main keyboard)";
    }

    const KeyboardInputMappings& qwerty_hid_map = KEYID_TO_HID_QWERTY();
    KeyboardKey key = qwerty_hid_map.get();
    if (auto iter = qwerty_hid_map.find(qtkey); iter != qwerty_hid_map.end()){
        ss << " mapped to QWERTY HID key " << KEYBOARDKEY_TO_STRING().at(iter->second);
    }else{
        ss << " has no QWERTY HID mapping";
    }

    const KeyboardInputMappings& azerty_hid_map = KEYID_TO_HID_AZERTY();
    if (auto iter = azerty_hid_map.find(qtkey); iter != azerty_hid_map.end()){
        ss << " mapped to AZERTY HID key " << KEYBOARDKEY_TO_STRING().at(iter->second);
    }else{
        ss << " has no AZERTY HID mapping";
    }

    logger.log(ss.str(), COLOR_BLUE);
}
#endif





Keyboard::Keyboard(Logger& logger){

}
Keyboard::~Keyboard(){
}


bool Keyboard::run_string_command(Milliseconds duration, const std::string& command){
#ifdef QT_CORE_LIB
    const KeyboardInputMappings& map = get_keyid_to_hid_map();

    for (char ch : command){
        char upper = std::toupper(static_cast<unsigned char>(ch));
        issue_key(
            nullptr,
            2*duration, duration, duration,
            map.get(static_cast<Qt::Key>(upper))
        );
    }
#endif
    return true;
}
void Keyboard::run_controller_input(const ControllerInputState& state){
    if (state.type() != ControllerInputType::HID_Keyboard){
        return;
    }

    const KeyboardInputState& lstate = static_cast<const KeyboardInputState&>(state);

//    WallClock timestamp;
    if (lstate.is_neutral()){
//        timestamp = current_time();
        cancel_all_commands();
    }else{
        replace_on_next_command();
//        timestamp = current_time();

        //  Merge the input into a KeyboardState. When multiple input
        //  sources are tracked, their KeyboardStates will be combined
        //  via operator+= (the union of pressed keys).
        KeyboardState controller_state;
        for (KeyboardKey key : lstate.keys()){
            KeyboardState key_state;
            key_state.keys.insert(key);
            controller_state += key_state;
        }

//        on_command_input(timestamp, controller_state);
        issue_keys(
            nullptr,
            2000ms, 2000ms, 0ms,
            std::vector<KeyboardKey>(controller_state.keys.begin(), controller_state.keys.end())
        );
    }

//    on_command_input(timestamp, controller_state);
}






}
}
