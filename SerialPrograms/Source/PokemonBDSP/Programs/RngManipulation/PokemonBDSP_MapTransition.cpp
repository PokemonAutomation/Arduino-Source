/*  BDSP Map Transition
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP_MapTransition.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


bool walk_until_black(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const JoystickPosition& direction, const std::string& place,
    Milliseconds timeout
){
    BlackScreenWatcher black(
        COLOR_RED, {0.1, 0.1, 0.8, 0.8}, 100, 10,
        BlackScreenWatcher::FinderType::PRESENT, 0ms
    );
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [direction, timeout](ProControllerContext& context){
            pbf_move_left_joystick(context, direction, timeout, 0ms);
        },
        {{black, 15ms}}
    );
    if (ret < 0){
        env.log("The screen never went black at " + place + ".", COLOR_ORANGE);
        return false;
    }
    return true;
}

double wait_until_shown(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock black_time, const std::string& place,
    Milliseconds timeout
){
    BlackScreenOverWatcher shown;
    if (wait_until(env.console, context, timeout, {{shown, 15ms}}) < 0){
        env.log("The screen stayed black at " + place + ".", COLOR_ORANGE);
        return -1;
    }
    return std::chrono::duration<double>(current_time() - black_time).count();
}


}
}
}
