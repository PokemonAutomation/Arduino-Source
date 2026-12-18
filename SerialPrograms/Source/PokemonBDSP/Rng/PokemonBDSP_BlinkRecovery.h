/*  BDSP Blink Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BlinkRecovery_H
#define PokemonAutomation_PokemonBDSP_BlinkRecovery_H

#include <stddef.h>
#include <stdint.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonTools/InferenceCallbacks/InferenceCallback.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP_AdvanceClock.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{



struct BlinkRecoveryConfig{
    uint8_t humanoids = 1;
    uint8_t max_humanoids = 0;
    double tick_seconds = BDSP_HUMANOID_TICK_SECONDS;
    double press_delay_seconds = BDSP_PRESS_DELAY_SECONDS;
    std::vector<uint8_t> slots;
    bool find_other_slots = false;
    size_t min_rolls_to_try = 44;
    size_t confirmation_events = 6;
    size_t window_events = 52;                              //  chosen for redundancy
    size_t max_failed_windows = 3;
    Seconds liveness_timeout = std::chrono::seconds(3600);  //  in case blinks are never arriving
    Seconds threshold_timeout = std::chrono::seconds(120);
    bool give_up_if_noisy = false;
    Seconds noisy_timeout = std::chrono::seconds(30);
    double noisy_threshold = 0.3;                           //  blinks are usually about 0.5 deep
    Seconds poll_interval = std::chrono::seconds(1);
    Seconds reanchor_interval = std::chrono::seconds(30);
    Seconds keep_awake_interval = std::chrono::seconds(180);
    Seconds blink_retention = std::chrono::seconds(180);
    size_t reanchor_blinks = 6;
    uint64_t reanchor_search_radius = 600;
    double max_reanchor_drift_seconds = 0.25;               //  a bigger move is a wrong match, not drift

    //  The game sometimes draws extra advances while waiting, which moves the state without moving the ticks.
    Seconds moved_check_interval = std::chrono::seconds(3);
    size_t moved_blinks = 4;
    uint64_t moved_search_radius = 30;

    size_t max_failed_with_candidate = 40;
    size_t max_candidate_drops = 3;
    size_t report_struggling_after = 25;

    //  Placing a known state (reidentify_state_from_blinks) from a few blinks per eye.
    size_t reidentify_blinks = 6;                           //  blinks per eye to start with
    size_t max_reidentify_blinks = 16;                      //  more are used while a pattern fits several places
    Seconds reidentify_timeout = std::chrono::seconds(120);
    double reidentify_agreement_ticks = 0.5;                //  how far the eyes' placements may differ
    Seconds placement_memory = std::chrono::seconds(90);    //  how long one eye's placement waits for the other
    size_t reidentify_min_eyes = 2;
};


struct BlinkRecovery{
    bool success = false;
    Pokemon::Xorshift128State state;
    AdvanceClock clock;
    size_t events = 0;
    std::string failure_reason;
    bool no_threshold = false;
    std::vector<double> thresholds;
    std::vector<uint8_t> slots;
    size_t anchor_stream = 0;
};



struct BlinkSceneConfig{
    std::function<bool(const ImageViewRGB32& frame)> frame_filter;
    double minimum_steadiness = 0.85;   //  how consistent the box must be to count as still
    size_t required_streak = 4;
    Seconds attempt_timeout = std::chrono::seconds(10);
    size_t press_retries = 10;
    Button retry_button = BUTTON_A;
    std::function<void(ProControllerContext& context)> retry_press;
};


//  Wait for movement/animations to settle before watching for blinks
bool wait_for_blink_scene(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    const BlinkSceneConfig& config,
    const std::string& scene_name
);

//  Find each eye inside its search box from its blinks, and set its eye_box.
//  On failure, report which eyes weren't found.
bool locate_scene_eyes(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<BdspEyeTemplate>& setups,
    std::string& failure_reason
);

void make_blink_watchers(
    VideoOverlay& overlay,
    const std::vector<BdspEyeTemplate>& setups,
    const std::vector<ImageRGB32>& eyes,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks
);

//  Each eye's slot, for BlinkRecoveryConfig::slots.
std::vector<uint8_t> eye_slots(const std::vector<BdspEyeTemplate>& eyes);


bool collect_blink_matches(
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<std::vector<BlinkMatchSample>>& matches,
    WallClock& origin
);


std::vector<std::vector<BlinkEvent>> build_blink_streams(
    const std::vector<std::vector<BlinkMatchSample>>& matches,
    const std::vector<double>& thresholds,
    WallClock origin
);


void keep_awake_if_due(ProControllerContext& context, WallClock& next, Seconds interval);


BlinkRecovery recover_state_from_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config
);

//  Find how far a known state has advanced.
//  Requires fewer blinks than starting over.
//  "narrow", if set, can shrink the search range for a chain based on the previously identified state.
BlinkRecovery reidentify_state_from_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const Pokemon::Xorshift128State& base_state,
    uint64_t search_min,
    uint64_t search_max,
    const std::function<void(WallClock first_blink, uint64_t& search_min, uint64_t& search_max)>& narrow = nullptr
);


enum class HoldOutcome{
    Ready,              //  time to leave for the press
    ReadyUnconfirmed,   //  time to leave, but the newest blinks did not fit the clock
    StateMoved,         //  "recovery" is renumbered, so the press has to be chosen again
};

struct HoldResult{
    HoldOutcome outcome = HoldOutcome::Ready;
    uint64_t new_base = 0;
};

//  Hold position, re-anchoring periodically, until the press is close enough.
//  Returns early if the state is found to have moved
HoldResult hold_and_reanchor(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkRecovery& recovery,
    const BlinkRecoveryConfig& config,
    uint64_t press_advance,
    double lead_seconds,
    RngStateDisplay& display
);


}
}
}
#endif
