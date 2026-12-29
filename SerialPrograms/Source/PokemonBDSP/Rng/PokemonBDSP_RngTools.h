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
#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "CommonFramework/Language.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Notifications/EventNotificationOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Watching for blinks.

//  Waits for a dialogue box to be up and the player to hold still.
//  "retry_button" is pressed again if the box does not come up.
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
bool wait_and_watch_eyes(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate> setups,
    const BlinkSceneConfig& scene, const std::string& scene_name,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
);

//  Solve the RNG state from the blinks the watchers see.
//  If no blink threshold can be set, find the eyes again and make new watchers, up to a few times.
//  "setups" are the eyes as first given, before they were found.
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

//  Have the user draw the eye box with "draw_box", then wait for the player to hold still in it.
//  If that never happens, the box may be in the wrong place, so ask again, up to a few times.
//  "eye_box" is set to the box drawn.
bool draw_steady_eye_box(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::function<ImageFloatBox()>& draw_box,
    const BlinkSceneConfig& scene, const std::string& scene_name,
    ImageFloatBox& eye_box
);

//  In the overworld, open the registered item menu so the idle animations stop,
//  and wait for the player to hold still.
//  "eye_box" is around the player's eye.
//  Then press B once, which leaves the box up but one press away from closing.
//  "minimum_steadiness" is how alike the eye must look from one check to the next to count as still.
bool open_player_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    double minimum_steadiness = BlinkSceneConfig().minimum_steadiness
);

//  With the registered item menu's last B press to come,
//  close the menu and press A to talk to the Pokemon next to the player.
//  The A press comes 1000ms after this starts.
void close_menu_and_talk(ProControllerContext& context, DpadPosition toward_pokemon);

//  In the overworld, start watching the player's eye.
//  "draw_box", if set, runs once the dialogue box is up
//  and returns the box to use instead of "eye_box".
//  "eye_box" is not checked then, since it may be in the wrong place.
//  "other_eyes" are watched too, after the player's.
bool start_eye_watcher(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    const std::function<ImageFloatBox()>& draw_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason,
    const std::vector<BdspEyeTemplate>& other_eyes = {},
    double minimum_steadiness = BlinkSceneConfig().minimum_steadiness
);

//  Back in the overworld after a menu: open the dialogue box again,
//  and drop what the watchers saw while the eye was covered.
bool return_to_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    double minimum_steadiness = BlinkSceneConfig().minimum_steadiness
);

//  With the player's blinks up, close the dialogue box and open the main menu right after,
//  so the player has no time to start an idle animation, which can advance the RNG.
//  Returns false if the menu could not be opened.
bool open_menu_from_blinks(SingleSwitchProgramEnvironment& env, ProControllerContext& context);


//  The state found from blinks.

//  Log the state, its seeds, and where the clock is.
void log_rng_state(Logger& logger, const BlinkRecovery& recovery);


//  Battles.

struct BattleShinyCheck{
    bool shiny = false;
    bool known = false;     //  whether the check could tell either way
};

//  At the start of a battle, check whether the wild Pokemon ("wild" true)
//  or the player's own is shiny.
//  A shiny sends "shiny_notification" with "title", "fields" and "target",
//  and records a video if "take_video" is set.
BattleShinyCheck check_battle_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool wild, std::chrono::seconds timeout, bool use_sound,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& target,
    bool take_video
);

//  Send "notification" for a shiny, and save "image" to the screenshots folder.
//  "fields" come first, such as from RngStateDisplay::notification_fields(). Then "target" is described.
//  If the target was not shiny, a note says that the shiny is something else.
void send_shiny_notification(
    SingleSwitchProgramEnvironment& env, EventNotificationOption& notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& target, const ImageViewRGB32& image
);

//  Send "notification" for a target hit, with a picture of the screen as it is now.
//  "fields" come first, as above. Then "made", the Pokemon that was made, is described.
void send_hit_notification(
    SingleSwitchProgramEnvironment& env, EventNotificationOption& notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& made
);

//  Catch the wild Pokemon with basic_catcher(), back to the overworld.
//  Returns false and sets "failure_reason" if it was not caught.
bool catch_wild(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug, std::string& failure_reason
);


//  Log the target aimed at. "label" is such as "Target" or "Reel-in target".
void log_target(
    Logger& logger, const std::string& label, uint64_t target_advance, const BdspPokemonDetails& target
);

//  After an attempt, log the actual advance against the target.
void log_advance_offset(Logger& logger, uint64_t target_advance, uint64_t actual_advance);


//  A correction to the number of advances between the last press and the Pokemon being made,
//  learned from how far the actual advances are from the targets.
//  This number changes from place to place, so it starts from the program's option and moves when
//  several attempts in a row come out early or late.
class AdvancesCorrection{
public:
    explicit AdvancesCorrection(size_t minimum_samples = 3, double threshold = 1.0);

    //  Start over from "value", the correction set in the options.
    void reset(int64_t value);

    int64_t value() const{ return m_value; }
    //  "base" with the correction added, and at least 0.
    uint64_t apply(uint64_t base) const{
        return (uint64_t)std::max<int64_t>(0, (int64_t)base + m_value);
    }

    //  Record how far an attempt's actual advance was from its target: positive when late.
    //  With more than one humanoid, a press in the wrong tick is whole ticks away,
    //  which is a timing problem and not handled by this correction. 
    //  Returns true if the correction changed.
    bool record(Logger& logger, int64_t offset, uint8_t humanoids, bool enabled);

private:
    size_t m_minimum_samples;
    double m_threshold;

    int64_t m_value = 0;
    std::vector<int64_t> m_offsets;
};


}
}
}
#endif
