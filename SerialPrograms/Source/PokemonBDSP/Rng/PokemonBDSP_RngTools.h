/*  BDSP RNG Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Smaller helpers for the RNG programs.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngTools_H
#define PokemonAutomation_PokemonBDSP_RngTools_H

#include <stddef.h>
#include <stdint.h>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP_BlinkRecovery.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Watching for blinks.

//  Waits for a dialogue box to be up and the player to hold still. "retry_button" is
//  pressed again if the box does not come up.
BlinkSceneConfig dialog_blink_scene(size_t press_retries, Button retry_button = BUTTON_A);

//  With the scene settled, find each eye, record it, and start watching for blinks.
//  Returns false with a reason if an eye could not be found or recorded.
bool watch_eyes(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
);

//  Wait for the scene to settle, then watch the eyes as above.
bool start_blink_watchers(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate> setups,
    const BlinkSceneConfig& scene, const std::string& scene_name,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
);

//  Solve the RNG state from the blinks the watchers see. If no blink threshold can be set,
//  find the eyes again and make new watchers, up to a few times. "setups" are the eyes as
//  first given, before they were found.
BlinkRecovery recover_state_or_find_eyes_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    BlinkRecoveryConfig config
);

//  The player's eye in the overworld.
std::vector<BdspEyeTemplate> player_eye(const ImageFloatBox& eye_box);

//  In the overworld, open the registered item menu: Plus, then up. Each time it opens,
//  the RNG advances once more.
void open_registered_items(ProControllerContext& context);

//  In the overworld, open the registered item menu so the idle animations stop, and wait
//  for the player to hold still. "eye_box" is around the player's eye. Then press B once,
//  which leaves the box up but one press away from closing.
bool open_player_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box
);

//  In the overworld, start watching the player's eye. "draw_box", if set, runs once the
//  player is holding still and returns the box to use instead of "eye_box". "other_eyes"
//  are watched too, after the player's.
bool start_eye_watcher(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    const std::function<ImageFloatBox()>& draw_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason,
    const std::vector<BdspEyeTemplate>& other_eyes = {}
);


//  The state found from blinks.

//  Log the state, its seeds, and where the clock is.
void log_rng_state(Logger& logger, const BlinkRecovery& recovery);

//  The state is numbered from the player's roll. Renumber it from the start of the tick,
//  so that presses fall on multiples of the humanoid count. "player_slot" is where the
//  player rolls within each tick.
void number_from_tick_start(BlinkRecovery& recovery, uint8_t player_slot);


}
}
}
#endif
