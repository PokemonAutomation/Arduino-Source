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
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Time.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonTools/Async/InferenceSession.h"
#include "CommonTools/InferenceCallbacks/InferenceCallback.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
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
    //  The tick length and press delay start from the game settings.
    BlinkRecoveryConfig();

    uint8_t humanoids = 1;
    uint8_t max_humanoids = 0;
    double tick_seconds;
    double press_delay_seconds;
    std::vector<uint8_t> slots;
    bool find_other_slots = false;
    size_t min_rolls_to_try = 32;
    size_t confirmation_events = 3;
    size_t window_events = 32;                              //  at least min_rolls_to_try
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

    size_t max_failed_with_candidate = 8;
    size_t max_candidate_drops = 3;

    //  Placing a known state (reidentify_state_from_blinks) from a few blinks per eye.
    size_t reidentify_blinks = 6;                           //  blinks per eye to start with
    size_t max_reidentify_blinks = 16;                      //  more are used while a pattern fits several places
    Seconds reidentify_timeout = std::chrono::seconds(120);
    double reidentify_agreement_ticks = 0.5;                //  how far the eyes' placements may differ
    Seconds placement_memory = std::chrono::seconds(90);    //  how long one eye's placement waits for the other
    size_t reidentify_min_eyes = 2;

    //  Placing a known state where Pokemon blink too (reidentify_state_from_pokemon_blinks).
    size_t pokemon_min_blinks = 6;                    //  blinks before the first search
    Seconds pokemon_timeout = std::chrono::seconds(300);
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


std::vector<std::vector<BlinkEvent>> build_blink_streams(
    const std::vector<std::vector<BlinkMatchSample>>& matches,
    const std::vector<double>& thresholds,
    WallClock origin
);


void keep_awake_if_due(ProControllerContext& context, WallClock& next, Seconds interval);


//  Shared with the Pokemon blink recovery and the hold.

//  If enough samples have been collected,
//  drop old ones in case a misread is preventing a solution.
void trim_to_window(
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    size_t keep
);

//  Each watcher's threshold, for the log.
std::string threshold_report(
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const std::vector<double>& thresholds
);

//  Total blinks held, and which stream holds the most of them.
size_t summarize_streams(const std::vector<std::vector<BlinkEvent>>& streams, size_t& longest);

//  Watches the eyes for as long as it exists, and reads their blinks.
//  It also keeps the screen from dimming while it waits.
class BlinkReader{
public:
    enum class Status{
        NoSamples,      //  an eye has not been seen yet
        NoThreshold,    //  an eye's threshold is not set yet
        Ready,
    };

    //  "thresholds", if given, are used as they are. If not, each is set from its eye's first blinks.
    //  "next_nudge", if given, carries when to next keep the screen awake from one reader to the next.
    BlinkReader(
        SingleSwitchProgramEnvironment& env, ProControllerContext& context,
        std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
        std::vector<PeriodicInferenceCallback>& callbacks,
        const BlinkRecoveryConfig& config,
        std::vector<double> thresholds = {},
        WallClock* next_nudge = nullptr
    );

    //  Wait one poll, or until "until" if that is sooner.
    void wait(WallClock until = WallClock::max());

    //  Read every blink seen so far into streams().
    Status read();

    //  True when any stream has grown since the last call.
    bool any_new_blinks();

    //  Log each blink once, after it can no longer turn from a single into a double.
    void log_new_blinks();

    std::vector<std::vector<BlinkEvent>>& streams(){ return m_streams; }
    WallClock origin() const{ return m_origin; }
    const std::vector<double>& thresholds() const{ return m_thresholds; }
    const std::vector<BlinkThresholdStats>& threshold_stats() const{ return m_threshold_stats; }

private:
    SingleSwitchProgramEnvironment& m_env;
    ProControllerContext& m_context;
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& m_watchers;
    const BlinkRecoveryConfig& m_config;
    WallClock m_own_nudge;
    WallClock& m_next_nudge;
    std::vector<double> m_thresholds;
    std::vector<BlinkThresholdStats> m_threshold_stats;
    std::vector<std::vector<BlinkEvent>> m_streams;
    WallClock m_origin = WallClock::max();
    std::vector<WallClock> m_newest_blink;
    std::vector<WallClock> m_last_logged;
    std::vector<size_t> m_logged_count;
    CancellableHolder<CancellableScope> m_subcontext;
    InferenceSession m_session;
};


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



}
}
}
#endif
