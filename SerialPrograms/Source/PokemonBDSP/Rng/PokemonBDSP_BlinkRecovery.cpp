/*  BDSP Blink Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceSession.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeLocator.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_BlinkRecoveryRecord.h"
#include "PokemonBDSP_StateReidentifier.h"
#include "PokemonBDSP_StateSolver.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  watches for movement where eyes will be, and returns ready when things are reasonably still
static bool blink_scene_ready(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    const BlinkSceneConfig& config,
    bool& filter_seen
){
    WallClock deadline = current_time() + config.attempt_timeout;
    std::vector<ImageRGB32> previous(setups.size());
    size_t streak = 0;
    double best_seen = -1;
    while (current_time() < deadline){
        pbf_wait(context, 250ms);
        context.wait_for_all_requests();

        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame || (config.frame_filter && !config.frame_filter(frame))){
            streak = 0;
            for (ImageRGB32& crop : previous){
                crop = ImageRGB32();
            }
            continue;
        }
        filter_seen = true;
        double worst = 1.0;
        for (size_t c = 0; c < setups.size(); c++){
            ImageRGB32 region = crop_at_reference_scale(frame, setups[c].search_box);
            worst = std::min(worst, eye_crop_best_match(region, previous[c]));
            previous[c] = crop_at_reference_scale(frame, setups[c].eye_box);
        }
        best_seen = std::max(best_seen, worst);
        if (worst < config.minimum_steadiness){
            streak = 0;
            continue;
        }
        if (++streak >= config.required_streak){
            env.log("Characters in position, worst eye steadiness "
                + tostr_default(worst) + ".");
            return true;
        }
    }
    env.log("Not settled yet; best worst-eye steadiness was " + tostr_default(best_seen) + ".");
    return false;
}

bool wait_for_blink_scene(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    const BlinkSceneConfig& config,
    const std::string& scene_name
){
    //  Recover from possible dropped button presses
    for (size_t attempt = 0; attempt < config.press_retries; attempt++){
        bool filter_seen = false;
        if (blink_scene_ready(env, context, setups, config, filter_seen)){
            return true;
        }
        if (config.frame_filter && filter_seen){
            env.log(scene_name + " reached but not holding still yet. Waiting again ("
                + std::to_string(attempt + 1) + " of " + std::to_string(config.press_retries)
                + ") without pressing.", COLOR_ORANGE);
            continue;
        }
        env.log(scene_name + " position not reached. A press was probably dropped. "
            "Pressing again (" + std::to_string(attempt + 1) + " of "
            + std::to_string(config.press_retries) + ").", COLOR_ORANGE);
        if (config.retry_press){
            config.retry_press(context);
        }else{
            pbf_press_button(context, config.retry_button, 100ms, 1200ms);
        }
        context.wait_for_all_requests();
    }
    env.log("Never reached the " + scene_name + " position. Giving up on this attempt.",
        COLOR_RED);
    return false;
}

static bool locate_scene_eyes_once(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<BdspEyeTemplate>& setups,
    std::string& failure_reason
){
    context.wait_for_all_requests();

    EyeLocateConfig config;
    if (GameSettings::instance().save_eye_locator_crops()){
        config.dump_folder = USER_FILE_PATH() + "/DebugDumps/EyeLocator/" + now_to_filestring() + "/";
        env.log("Saving eye locator crops to " + config.dump_folder);
    }

    std::vector<EyeLocateResult> located;
    {
        std::vector<std::unique_ptr<OverlayBoxScope>> searching;
        for (const BdspEyeTemplate& setup : setups){
            searching.emplace_back(std::make_unique<OverlayBoxScope>(
                env.console.overlay(), COLOR_YELLOW, setup.search_box, "Finding " + setup.label
            ));
        }
        located = locate_eyes(
            env.logger(), env.console.video(), static_cast<CancellableScope&>(context),
            setups, config
        );
    }

    failure_reason.clear();
    for (size_t c = 0; c < setups.size(); c++){
        if (located[c].success){
            setups[c].eye_box = located[c].eye_box;
            continue;
        }
        failure_reason += (failure_reason.empty() ? "" : "; ")
            + std::string("could not find ") + setups[c].label + "'s eye: "
            + located[c].failure_reason;
    }
    return failure_reason.empty();
}

//  The search box, grown to leave room for sway around the eye.
static ImageFloatBox box_with_sway_room(const BdspEyeTemplate& setup){
    //  6 pixels at 1080p. The sway is up to about 4 pixels each way.
    const double room_x = 6.0 / 1920;
    const double room_y = 6.0 / 1080;
    const ImageFloatBox& eye = setup.eye_box;
    double x0 = std::max(0.0, eye.x - room_x);
    double y0 = std::max(0.0, eye.y - room_y);
    double x1 = std::min(1.0, eye.x + eye.width + room_x);
    double y1 = std::min(1.0, eye.y + eye.height + room_y);
    ImageFloatBox box = setup.search_box;
    box.merge_with(ImageFloatBox(x0, y0, x1 - x0, y1 - y0));
    return box;
}

bool locate_scene_eyes(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<BdspEyeTemplate>& setups,
    std::string& failure_reason
){
    for (size_t attempt = 1;; attempt++){
        if (locate_scene_eyes_once(env, context, setups, failure_reason)){
            for (BdspEyeTemplate& setup : setups){
                setup.search_box = box_with_sway_room(setup);
            }
            return true;
        }
        //  Three tries.
        //  A try can miss when the few blinks it sees happen to land in different places.
        if (attempt >= 3){
            return false;
        }
        env.log("Looking for the eyes again (try " + std::to_string(attempt + 1) + " of 3).",
            COLOR_ORANGE);
    }
}

void make_blink_watchers(
    VideoOverlay& overlay,
    const std::vector<BdspEyeTemplate>& setups,
    const std::vector<ImageRGB32>& eyes,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks
){
    for (size_t c = 0; c < setups.size(); c++){
        watchers.emplace_back(std::make_unique<EyeBlinkWatcher>(
            setups[c].label, eyes[c], setups[c].search_box, overlay,
            c == 0 ? COLOR_CYAN : COLOR_YELLOW
        ));
    }
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        callbacks.emplace_back(*watcher, 16ms);
    }
}


std::vector<uint8_t> eye_slots(const std::vector<BdspEyeTemplate>& eyes){
    std::vector<uint8_t> slots;
    for (const BdspEyeTemplate& eye : eyes){
        slots.emplace_back(eye.slot);
    }
    return slots;
}


bool collect_blink_matches(
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<std::vector<BlinkMatchSample>>& matches,
    WallClock& origin
){
    matches.clear();
    origin = WallClock::max();
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        matches.emplace_back(watcher->samples());
        if (matches.back().empty()){
            return false;
        }
        origin = std::min(origin, matches.back()[0].timestamp);
    }
    return true;
}

std::vector<std::vector<BlinkEvent>> build_blink_streams(
    const std::vector<std::vector<BlinkMatchSample>>& matches,
    const std::vector<double>& thresholds,
    WallClock origin
){
    const double unfinished_seconds = 0.7;  //  Very recent blinks may not yet be finished

    std::vector<std::vector<BlinkEvent>> streams;
    for (size_t c = 0; c < matches.size(); c++){
        std::vector<BlinkEvent> stream = group_blinks(extract_blinks(matches[c], thresholds[c], origin));
        if (!matches[c].empty()){
            double newest = std::chrono::duration_cast<std::chrono::duration<double>>(
                matches[c].back().timestamp - origin
            ).count();
            while (!stream.empty() && stream.back().seconds > newest - unfinished_seconds){
                stream.pop_back();
            }
        }
        //  A blink's time is the middle of the eye closing. The roll happens when it starts.
        for (BlinkEvent& event : stream){
            //  The eye starts to close about 0.08s earlier.
            //  Measured on the lakefront: 0.074s for the player and 0.091s for Barry.
            event.seconds -= 0.08;
        }
        streams.emplace_back(std::move(stream));
    }
    return streams;
}

//  If enough samples have been collected, 
//  drop old ones in case a misread is preventing a solution
static void trim_to_window(
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    size_t keep
){
    //  cut blinks before a shared time for all watchers
    double cut = 0;
    bool any = false;
    for (const std::vector<BlinkEvent>& stream : streams){
        if (stream.size() <= keep){
            //  Some watcher has no more than it should keep: trimming would cost it blinks.
            return;
        }
        double oldest_kept = stream[stream.size() - keep].seconds;
        cut = any ? std::min(cut, oldest_kept) : oldest_kept;
        any = true;
    }
    if (!any){
        return;
    }
    //  A second before the oldest blink being kept, so its whole dip survives.
    WallClock keep_from = origin + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(cut - 1.0)
    );
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        watcher->discard_before(keep_from);
    }
}

//  Sets each watcher's threshold once, as soon as it has seen enough blinks.
//  Returns false while any watcher is still waiting.
static bool set_thresholds(
    const std::vector<std::vector<BlinkMatchSample>>& matches,
    std::vector<double>& thresholds,
    std::vector<BlinkThresholdStats>& stats
){
    bool all_set = true;
    for (size_t w = 0; w < matches.size(); w++){
        if (thresholds[w] <= 0){
            thresholds[w] = blink_threshold(matches[w], &stats[w]);
        }
        all_set = all_set && thresholds[w] > 0;
    }
    return all_set;
}

static std::string threshold_report(
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const std::vector<double>& thresholds,
    const std::vector<BlinkThresholdStats>& stats
){
    std::string report;
    for (size_t w = 0; w < watchers.size(); w++){
        report += (report.empty() ? "" : ", ") + watchers[w]->label() + " "
            + tostr_fixed(thresholds[w], 3) + " (blinks " + tostr_fixed(stats[w].typical_depth, 3) + " deep)";
    }
    return report;
}

//  Why the watchers still without a threshold do not have one.
static std::string no_threshold_report(
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const std::vector<double>& thresholds,
    const std::vector<BlinkThresholdStats>& stats
){
    std::string report;
    for (size_t w = 0; w < watchers.size(); w++){
        if (thresholds[w] > 0){
            continue;
        }
        report += (report.empty() ? "" : "; ") + watchers[w]->label()
            + ": noise " + tostr_fixed(stats[w].noise, 3)
            + ", dips counted past " + tostr_fixed(stats[w].threshold, 3)
            + ", deepest " + tostr_fixed(stats[w].deepest, 3)
            + ", " + std::to_string(stats[w].dips) + " dip(s)";
    }
    return report;
}

//  Whether a watcher still without a threshold is too noisy for blinks to stand out.
static bool too_noisy(
    const std::vector<double>& thresholds,
    const std::vector<BlinkThresholdStats>& stats,
    double noisy_threshold
){
    for (size_t w = 0; w < thresholds.size(); w++){
        if (thresholds[w] <= 0 && stats[w].threshold > noisy_threshold){
            return true;
        }
    }
    return false;
}

//  Total blinks held, and which stream holds the most of them.
static size_t summarize_streams(
    const std::vector<std::vector<BlinkEvent>>& streams, size_t& longest
){
    longest = 0;
    size_t events = 0;
    for (size_t c = 0; c < streams.size(); c++){
        events += streams[c].size();
        if (streams[c].size() > streams[longest].size()){
            longest = c;
        }
    }
    return events;
}

//  returns true when any stream has grown since the last call
//  used to only resolve when there is new information
static bool any_new_blinks(
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    std::vector<WallClock>& newest_blink
){
    bool fresh = false;
    for (size_t w = 0; w < streams.size(); w++){
        if (streams[w].empty()){
            continue;
        }
        WallClock newest = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(streams[w].back().seconds)
        );
        if (newest > newest_blink[w] + std::chrono::seconds(1)){
            fresh = true;
        }
        newest_blink[w] = std::max(newest_blink[w], newest);
    }
    return fresh;
}


//  Logs each blink once, after it can no longer turn from a single into a double.
class BlinkLogger{
public:
    explicit BlinkLogger(size_t watchers)
        : m_last(watchers, WallClock::min())
        , m_count(watchers, 0)
    {}

    void log_new(
        Logger& logger,
        const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
        const std::vector<std::vector<BlinkEvent>>& streams,
        WallClock origin
    ){
        //  A blink's time moves a little each time the streams are rebuilt,
        //  so anything this close to the last one logged is that same blink.
        const WallDuration SAME_BLINK = 300ms;
        WallClock settled = current_time() - 800ms;
        for (size_t w = 0; w < streams.size() && w < m_last.size(); w++){
            for (const BlinkEvent& event : streams[w]){
                WallClock when = origin + std::chrono::duration_cast<WallDuration>(
                    std::chrono::duration<double>(event.seconds)
                );
                if (when > settled || when <= m_last[w] + SAME_BLINK){
                    continue;
                }
                m_count[w]++;
                std::string text = watchers[w]->label() + " blink #" + std::to_string(m_count[w])
                    + ": " + (event.type == BlinkType::Double ? "double" : "single");
                if (m_last[w] != WallClock::min()){
                    double gap = std::chrono::duration<double>(when - m_last[w]).count();
                    text += ", " + tostr_fixed(gap, 2) + "s after the last (about "
                        + std::to_string((long long)std::llround(gap / BDSP_HUMANOID_TICK_SECONDS))
                        + " ticks)";
                }
                logger.log(text + ".");
                m_last[w] = when;
            }
        }
    }

private:
    std::vector<WallClock> m_last;
    std::vector<size_t> m_count;
};


//  prevent the screen from dimming with the right joystick
void keep_awake_if_due(ProControllerContext& context, WallClock& next, Seconds interval){
    if (current_time() < next){
        return;
    }
    pbf_move_right_joystick(context, {1.0, 0.0}, 80ms, 0ms);
    context.wait_for_all_requests();
    next = current_time() + interval;
}


//  Add every way to give each watcher from "next" on a slot that no earlier watcher has.
static void add_slot_orders(
    std::vector<uint8_t>& slots, size_t next, uint8_t count,
    std::vector<std::vector<uint8_t>>& orders
){
    if (next == slots.size()){
        if (orders.empty() || slots != orders[0]){
            orders.emplace_back(slots);
        }
        return;
    }
    for (uint8_t slot = 0; slot < count; slot++){
        auto used_end = slots.begin() + next;
        if (std::find(slots.begin(), used_end, slot) != used_end){
            continue;
        }
        slots[next] = slot;
        add_slot_orders(slots, next + 1, count, orders);
    }
}


BlinkRecovery recover_state_from_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config
){
    BlinkRecovery ret;

    size_t give_up_after = config.max_failed_windows * config.window_events;
    size_t failed_solves = 0;
    size_t candidate_drops = 0;

    bool reported_struggling = false;

    std::vector<double> thresholds(watchers.size(), -1);
    std::vector<BlinkThresholdStats> threshold_stats(watchers.size());
    bool reported_thresholds = false;

    bool have_candidate = false;
    Xorshift128State candidate;
    size_t candidate_events = 0;
    std::vector<WallClock> newest_blink(watchers.size(), WallClock::min());
    BlinkLogger blink_log(watchers.size());

    WallClock next_nudge = current_time() + config.keep_awake_interval;

    //  Only trips if blinks stop arriving entirely, since no blink means no failed solve
    WallClock deadline = current_time() + config.liveness_timeout;
    WallClock threshold_start = current_time();

    std::string record_folder = start_recovery_record(env, watchers);
    RecoveryTrace trace;
    std::vector<uint8_t> candidate_slots;
    //  The humanoid count the candidate solved with.
    //  Fixed unless config.max_humanoids asks for the count to be found.
    uint8_t humanoids = config.humanoids;
    bool ever_candidate = false;
    auto finish = [&](const std::string& outcome){
        std::string kind = ret.success ? "solved"
            : have_candidate ? "candidate"
            : ever_candidate ? "dropped_candidate" : "none";
        write_recovery_record(
            env, record_folder, watchers, humanoids, trace, outcome, ret.failure_reason, kind,
            ret.success ? ret.state : candidate, ret.success ? ret.slots : candidate_slots
        );
    };

    //  Held across the whole loop
    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    while (true){
        if (failed_solves >= give_up_after){
            ret.failure_reason = "no RNG state solved over "
                + std::to_string(give_up_after) + " blinks";
            finish("failed");
            return ret;
        }
        if (current_time() > deadline){
            ret.failure_reason = "no RNG state solved in "
                + std::to_string(config.liveness_timeout.count() / 60) + " minutes";
            finish("failed");
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);

        keep_awake_if_due(context, next_nudge, config.keep_awake_interval);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watchers, matches, origin)){
            continue;
        }

        if (!set_thresholds(matches, thresholds, threshold_stats)){
            WallDuration waited = current_time() - threshold_start;
            bool noisy = config.give_up_if_noisy && waited > config.noisy_timeout
                && too_noisy(thresholds, threshold_stats, config.noisy_threshold);
            if (noisy || waited > config.threshold_timeout){
                Seconds limit = noisy ? config.noisy_timeout : config.threshold_timeout;
                ret.no_threshold = true;
                ret.failure_reason = "no blink threshold could be set in "
                    + std::to_string(limit.count())
                    + " seconds, so the eye was probably not found in the right place ("
                    + no_threshold_report(watchers, thresholds, threshold_stats) + ")";
                finish("failed");
                return ret;
            }
            display.set_note("Determining blink threshold...");
            continue;
        }
        if (!reported_thresholds){
            reported_thresholds = true;
            env.log("Blink thresholds: " + threshold_report(watchers, thresholds, threshold_stats) + ".");
        }
        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(matches, thresholds, origin);
        blink_log.log_new(env.logger(), watchers, streams, origin);

        size_t longest = 0;
        size_t events = summarize_streams(streams, longest);
        display.set_progress(events, config.min_rolls_to_try + config.confirmation_events);

        //  don't trim if there is a candidate (the solution is pinned to the earliest blink)
        if (!have_candidate){
            trim_to_window(watchers, streams, origin, config.window_events / streams.size());
        }

        //  the count doesn't change once the window is full, so growth is the signal
        if (!any_new_blinks(streams, origin, newest_blink)){
            continue;
        }
        if (streams[longest].size() < 3){
            continue;
        }

        TickFit fit = fit_tick_period(streams[longest]);
        if (!(fit.period_seconds > 0)){
            continue;
        }

        trace.streams = streams;
        trace.thresholds = thresholds;
        trace.period_seconds = fit.period_seconds;
        trace.origin = origin;

        if (have_candidate && events < candidate_events + config.confirmation_events){
            continue;
        }

        if (events < config.min_rolls_to_try){
            continue;
        }

        //  Humanoid counts to try: the candidate's, the configured one,
        //  or each count up to config.max_humanoids when the count is being found.
        uint8_t lowest_count = config.humanoids;
        uint8_t highest_count = config.humanoids;
        if (have_candidate){
            lowest_count = highest_count = humanoids;
        }else if (config.max_humanoids > config.humanoids){
            highest_count = config.max_humanoids;
        }

        BlinkSolveResult solved;
        std::vector<uint8_t> winning_slots;
        uint8_t winning_count = 0;
        std::string last_failure;
        for (uint8_t count = lowest_count; count <= highest_count && !solved.success; count++){
            //  The scene's slot order first, then every other rotation in case it is wrong.
            //  There may be more humanoids than watchers.
            //  Unwatched NPCs add no equations.
            std::vector<std::vector<uint8_t>> slot_orders;
            if (config.find_other_slots){
                //  The candidate's slots first, then every way to place the watchers in the tick.
                //  Moving all of them by the same amount only renumbers the state,
                //  so each placement is tried once, with the earliest at slot 0.
                if (have_candidate && candidate_slots.size() == streams.size()){
                    slot_orders.emplace_back(candidate_slots);
                }
                std::vector<std::vector<uint8_t>> all;
                std::vector<uint8_t> slots(streams.size());
                add_slot_orders(slots, 0, count, all);
                for (std::vector<uint8_t>& order : all){
                    if (*std::min_element(order.begin(), order.end()) == 0
                        && (slot_orders.empty() || order != slot_orders[0])
                    ){
                        slot_orders.emplace_back(std::move(order));
                    }
                }
            }else if (config.slots.size() == streams.size()){
                slot_orders.emplace_back(config.slots);
            }
            for (uint8_t rotation = 0; rotation < count && !config.find_other_slots; rotation++){
                std::vector<uint8_t> slots(streams.size());
                for (size_t s = 0; s < streams.size(); s++){
                    slots[s] = (uint8_t)((s + rotation) % count);
                }
                if (slot_orders.empty() || slots != slot_orders[0]){
                    slot_orders.emplace_back(std::move(slots));
                }
            }

            for (const std::vector<uint8_t>& slots : slot_orders){
                std::vector<BlinkSample> samples;
                std::string failure;
                if (!build_samples(streams, slots, count, fit.period_seconds, samples, failure)){
                    last_failure = failure;
                    continue;
                }
                BlinkSolveResult attempt_result = solve_state_from_samples(samples, nullptr);
                if (attempt_result.success){
                    solved = attempt_result;
                    winning_slots = slots;
                    winning_count = count;
                    break;
                }
                last_failure = attempt_result.failure_reason;
            }
        }
        if (!solved.success){
            failed_solves++;
            env.log(
                std::to_string(events) + " rolls seen, no solution yet."
                + (last_failure.empty() ? "" : " " + last_failure)
            );
            if (have_candidate && failed_solves % 10 == 1){
                env.log(
                    "Provisional state against the blinks: " + describe_disagreements(
                        candidate, streams, candidate_slots, humanoids,
                        fit.period_seconds, watchers
                    ),
                    COLOR_ORANGE
                );
            }
            if (!reported_struggling && failed_solves >= config.report_struggling_after){
                reported_struggling = true;
                env.log(
                    "Still no solution after " + std::to_string(failed_solves)
                    + " tries. Reading with: "
                    + threshold_report(watchers, thresholds, threshold_stats)
                    + ", tick " + tostr_default(fit.period_seconds) + "s.",
                    COLOR_ORANGE
                );
            }
            if (have_candidate && failed_solves >= config.max_failed_with_candidate){
                candidate_drops++;
                if (candidate_drops >= config.max_candidate_drops){
                    ret.failure_reason = "every state solved from these blinks was then "
                        "contradicted by the next ones (" + std::to_string(candidate_drops)
                        + " dropped), so they cannot be read reliably";
                    finish("failed");
                    return ret;
                }
                env.log(
                    "No solution in " + std::to_string(failed_solves) + " tries while "
                    "holding a state, so that state was probably wrong. Dropping it so "
                    "old blinks can age out again (drop " + std::to_string(candidate_drops)
                    + " of " + std::to_string(config.max_candidate_drops) + ").",
                    COLOR_ORANGE
                );
                have_candidate = false;
                candidate_events = 0;
            }
            continue;
        }
        failed_solves = 0;

        if (!config.find_other_slots && !config.slots.empty() && winning_slots != config.slots){
            env.log("The state solved with a different slot order than the scene lists.", COLOR_ORANGE);
        }
        if (solved.missed_blink_advance.has_value()){
            env.log(
                "The state allows for one blink that was not seen, at advance "
                + std::to_string(*solved.missed_blink_advance) + ".",
                COLOR_ORANGE
            );
        }
        if (!have_candidate){
            env.log("Provisional state " + solved.state.to_string() + " from "
                + std::to_string(events) + " rolls"
                + (config.max_humanoids > config.humanoids
                    ? " with " + std::to_string(winning_count) + " humanoid(s)"
                    : "")
                + ". Collecting " + std::to_string(config.confirmation_events) + " more to confirm.");
            humanoids = winning_count;
            have_candidate = true;
            candidate = solved.state;
            candidate_slots = winning_slots;
            ever_candidate = true;
            candidate_events = events;
            continue;
        }
        if (solved.state != candidate){
            env.log(
                "The RNG state changed as more blinks arrived, so the earlier one was "
                "wrong. Continuing.",
                COLOR_ORANGE
            );
            candidate = solved.state;
            candidate_slots = winning_slots;
            candidate_events = events;
            continue;
        }

        uint64_t anchor_advance = 0;
        double anchor_seconds = 0;
        size_t anchor_stream = 0;
        if (!last_blink_anchor(
            streams, winning_slots, humanoids, fit.period_seconds,
            anchor_advance, anchor_seconds, anchor_stream
        )){
            ret.failure_reason = "the RNG state was found but no blink could anchor the clock";
            finish("failed");
            return ret;
        }
        //  Re-anchoring reads the watcher with the deepest blinks
        size_t newest_stream = anchor_stream;
        for (size_t w = 0; w < threshold_stats.size(); w++){
            if (threshold_stats[w].typical_depth > threshold_stats[anchor_stream].typical_depth){
                anchor_stream = w;
            }
        }
        //  Every character rolls at the same moment, so anchor on that watcher's roll in the same tick.
        //  Re-anchoring expects the anchor to be on its slot.
        anchor_advance = anchor_advance + winning_slots[anchor_stream] - winning_slots[newest_stream];
        env.log("Re-anchoring will read " + watchers[anchor_stream]->label() + "'s blinks.");
        if (config.find_other_slots){
            std::string found;
            for (size_t w = 0; w < winning_slots.size(); w++){
                found += (w == 0 ? "" : ", ") + watchers[w]->label() + " "
                    + std::to_string(winning_slots[w]);
            }
            env.log("Slots in the tick found from the blinks: " + found + ".", COLOR_BLUE);
        }
        ret.anchor_stream = anchor_stream;
        ret.clock.anchor_advance = anchor_advance;
        ret.clock.anchor_time = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(anchor_seconds)
        );
        ret.clock.tick_seconds = config.tick_seconds;
        ret.clock.press_delay_seconds = config.press_delay_seconds;
        ret.clock.humanoids = humanoids;
        ret.state = solved.state;
        ret.events = events;
        ret.thresholds = thresholds;
        ret.slots = winning_slots;
        ret.success = true;
        finish("solved");
        return ret;
    }
}


BlinkRecovery reidentify_state_from_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const Xorshift128State& base_state,
    uint64_t search_min,
    uint64_t search_max,
    const std::function<void(WallClock first_blink, uint64_t& search_min, uint64_t& search_max)>& narrow
){
    BlinkRecovery ret;

    if (config.humanoids == 0){
        ret.failure_reason = "the scene's humanoid count is not known";
        return ret;
    }
    if (config.reidentify_blinks < 2){
        ret.failure_reason = "at least two blinks are needed to measure an interval";
        return ret;
    }

    std::vector<double> thresholds(watchers.size(), -1);
    std::vector<BlinkThresholdStats> threshold_stats(watchers.size());
    std::vector<WallClock> newest_blink(watchers.size(), WallClock::min());
    BlinkLogger blink_log(watchers.size());

    //  Blinks used per eye.
    //  Grown per eye while that eye's pattern fits several places:
    //  growing it for every eye could push another past what it can still match.
    std::vector<size_t> want(watchers.size(), config.reidentify_blinks);

    WallClock next_nudge = current_time() + config.keep_awake_interval;
    WallClock deadline = current_time() + config.reidentify_timeout;

    std::string last_failure;
    std::string no_threshold;   //  set while there is no blink threshold
    bool reported_disagreement = false;
    bool reported_withheld = false;
    bool reported_unverified = false;

    struct Placement{
        size_t stream;
        uint64_t advance;       //  advance of the chain's last blink
        WallClock time;         //  when that last blink was seen
        double seconds;         //  the chain's length in seconds
        uint64_t span_ticks;    //  ticks the chain claims to span
        size_t blinks;
        std::vector<uint32_t> intervals;
        std::string types;      //  S or D per blink, in order
        WallClock found_at{};
    };
    //  Kept between passes, so an eye that placed a moment ago can confirm one placing now.
    std::vector<Placement> remembered;

    std::string record_folder = start_recovery_record(env, watchers);
    RecoveryTrace trace;
    auto finish = [&](const std::string& outcome){
        write_recovery_record(
            env, record_folder, watchers, config.humanoids, trace, outcome, ret.failure_reason,
            ret.success ? "placed" : "none", base_state, config.slots
        );
    };

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = !no_threshold.empty()
                ? "no blink threshold could be set (" + no_threshold + ")"
                : last_failure.empty()
                ? "no blinks arrived to place against the known state"
                : last_failure;
            finish("failed");
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);

        keep_awake_if_due(context, next_nudge, config.keep_awake_interval);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watchers, matches, origin)){
            continue;
        }
        if (!set_thresholds(matches, thresholds, threshold_stats)){
            no_threshold = no_threshold_report(watchers, thresholds, threshold_stats);
            display.set_note("Determining blink threshold...");
            continue;
        }
        no_threshold.clear();

        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(matches, thresholds, origin);
        blink_log.log_new(env.logger(), watchers, streams, origin);

        size_t longest = 0;
        size_t events = summarize_streams(streams, longest);
        size_t wanted_total = 0;
        bool any_ready = false;
        for (size_t w = 0; w < streams.size(); w++){
            wanted_total += want[w];
            any_ready = any_ready || streams[w].size() >= want[w];
        }
        display.set_progress(events, wanted_total);

        if (!any_new_blinks(streams, origin, newest_blink) || !any_ready){
            continue;
        }

        TickFit fit = fit_tick_period(streams[longest]);
        if (!(fit.period_seconds > 0)){
            continue;
        }
        trace.streams = streams;
        trace.thresholds = thresholds;
        trace.period_seconds = fit.period_seconds;
        trace.origin = origin;

        //  Each eye places the state on its own, so one misreading eye can't block another.
        std::vector<Placement> placements;
        WallClock stale_before = current_time() - config.placement_memory;
        for (const Placement& kept : remembered){
            if (kept.found_at >= stale_before){
                placements.emplace_back(kept);
            }
        }

        for (size_t w = 0; w < streams.size(); w++){
            const std::vector<BlinkEvent>& stream = streams[w];
            if (stream.size() < want[w]){
                continue;
            }
            size_t chain_start = stream.size() - want[w];
            std::vector<uint32_t> intervals;
            if (!blink_intervals(stream, chain_start, fit.period_seconds, intervals)){
                continue;
            }

            ReidentifyRequest request;
            request.base_state = base_state;
            request.humanoids = config.humanoids;
            request.method = ReidentifyMethod::Intervals;
            request.intervals = intervals;
            request.search_min = search_min;
            request.search_max = search_max;
            if (narrow){
                //  The search range is for the chain's first blink.
                WallClock first_blink = origin + std::chrono::duration_cast<WallDuration>(
                    std::chrono::duration<double>(stream[chain_start].seconds)
                );
                narrow(first_blink, request.search_min, request.search_max);
                if (request.search_min > request.search_max){
                    continue;
                }
            }

            ReidentifyResult found = reidentify_advances(request, nullptr);
            if (!found.success){
                last_failure = watchers[w]->label() + ": " + found.failure_reason;
                //  A longer pattern fits fewer places.
                if (found.ambiguous && want[w] < config.max_reidentify_blinks){
                    want[w]++;
                }
                continue;
            }

            //  Check the placement against every blink this eye holds, not just the chain.
            std::vector<uint32_t> all_intervals;
            if (blink_intervals(stream, 0, fit.period_seconds, all_intervals)){
                std::vector<uint64_t> ticks{0};
                for (uint32_t interval : all_intervals){
                    ticks.emplace_back(ticks.back() + interval);
                }
                uint64_t to_chain = 0;
                for (size_t c = 0; c < chain_start && c < all_intervals.size(); c++){
                    to_chain += all_intervals[c];
                }
                uint64_t back = to_chain * config.humanoids;
                uint64_t stream_first = found.advances_to_first_blink >= back
                    ? found.advances_to_first_blink - back
                    : 0;

                PlacementCheck check = check_placement_against_stream(
                    base_state, stream_first, config.humanoids, ticks
                );
                if (!check.consistent){
                    last_failure = watchers[w]->label() + ": the placement disagrees with "
                        + std::to_string(check.missing) + " roll(s) the RNG says blinked and "
                        + std::to_string(check.spurious) + " blink(s) it says did not, over "
                        + std::to_string(check.rolls_checked) + " rolls";
                    if (!reported_unverified){
                        reported_unverified = true;
                        env.log("Placement failed verification: " + last_failure + ".",
                            COLOR_ORANGE);
                    }
                    continue;
                }
            }

            uint64_t span_ticks = 0;
            for (uint32_t interval : intervals){
                span_ticks += interval;
            }
            std::string types;
            for (size_t c = chain_start; c < stream.size(); c++){
                types += stream[c].type == BlinkType::Double ? 'D' : 'S';
            }
            Placement placed{
                w, found.advances_to_last_blink,
                origin + std::chrono::duration_cast<WallDuration>(
                    std::chrono::duration<double>(stream.back().seconds)
                ),
                stream.back().seconds - stream[chain_start].seconds, span_ticks, want[w],
                intervals, types, current_time()
            };

            //  The newest placement for an eye replaces any older one.
            for (std::vector<Placement>* list : {&placements, &remembered}){
                bool replaced = false;
                for (Placement& kept : *list){
                    if (kept.stream == w){
                        kept = placed;
                        replaced = true;
                        break;
                    }
                }
                if (!replaced){
                    list->emplace_back(placed);
                }
            }
        }

        if (placements.empty()){
            //  Nothing placed yet, so keep the held samples from growing without bound.
            WallClock keep_from = current_time() - config.blink_retention;
            for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
                watcher->discard_before(keep_from);
            }
            continue;
        }

        //  For the log: each eye's chain, so a wrong placement can be diagnosed later.
        auto describe_chains = [&]() -> std::string{
            std::vector<double> phases;
            blink_stream_phases(streams, fit.period_seconds, phases);
            std::string chains;
            for (const Placement& p : placements){
                double elapsed = p.seconds / fit.period_seconds;
                chains += (chains.empty() ? "" : "; ")
                    + watchers[p.stream]->label() + " "
                    + std::to_string(p.blinks) + " blinks, chain claims "
                    + std::to_string(p.span_ticks) + " ticks over "
                    + tostr_fixed(elapsed, 2) + " elapsed, last advance "
                    + std::to_string(p.advance);
                if (p.stream < phases.size()){
                    chains += ", phase " + tostr_fixed(phases[p.stream], 3);
                }
                chains += ", types " + p.types + ", intervals";
                for (uint32_t interval : p.intervals){
                    chains += " " + std::to_string(interval);
                }
            }
            return chains;
        };

        //  Each placed advance is first moved back to its tick's first roll using the eye's slot
        //  A tick can start on an advance that is not a multiple of the number of blinking NPCs
        bool slots_known = config.slots.size() == watchers.size();
        bool agree = true;
        std::string report;
        for (size_t a = 0; a + 1 < placements.size(); a++){
            for (size_t b = a + 1; b < placements.size(); b++){
                double predicted = std::chrono::duration_cast<std::chrono::duration<double>>(
                    placements[b].time - placements[a].time
                ).count() / fit.period_seconds;
                int64_t start_a = (int64_t)placements[a].advance
                    - (slots_known ? config.slots[placements[a].stream] : 0);
                int64_t start_b = (int64_t)placements[b].advance
                    - (slots_known ? config.slots[placements[b].stream] : 0);
                if (slots_known && (start_b - start_a) % config.humanoids != 0){
                    //  The two eyes' rolls don't line up with their slots.
                    agree = false;
                }
                double actual = (double)(start_b - start_a) / config.humanoids;
                double residual = actual - predicted;
                report += (report.empty() ? "" : ", ")
                    + watchers[placements[a].stream]->label() + " vs "
                    + watchers[placements[b].stream]->label() + " "
                    + tostr_fixed(residual, 2);
                if (std::abs(residual) > config.reidentify_agreement_ticks){
                    agree = false;
                }
            }
        }

        if (placements.size() < config.reidentify_min_eyes){
            last_failure = "only " + watchers[placements[0].stream]->label()
                + " could place the state, and a placement no other eye confirms is not "
                "trusted";
            if (!reported_withheld){
                reported_withheld = true;
                env.log("Placement withheld: " + last_failure + ".", COLOR_ORANGE);
            }
            continue;
        }
        if (!agree){
            last_failure = "the eyes disagree about where the state is by "
                + report + " tick(s), so at least one is misreading blinks";
            if (!reported_disagreement){
                reported_disagreement = true;
                env.log("Placement rejected: " + last_failure + ".", COLOR_ORANGE);
                env.log("Chains: " + describe_chains() + ".", COLOR_ORANGE);
            }
            continue;
        }

        //  Anchor on the most recent blink, the same rule as last_blink_anchor().
        const Placement* best = &placements[0];
        for (const Placement& p : placements){
            if (p.time > best->time){
                best = &p;
            }
        }
        //  Re-anchoring reads the eye with the deepest blinks, as after a solve.
        size_t reanchor_stream = 0;
        for (size_t w = 0; w < threshold_stats.size(); w++){
            if (threshold_stats[w].typical_depth > threshold_stats[reanchor_stream].typical_depth){
                reanchor_stream = w;
            }
        }

        //  The clock and target search take each tick to start on a multiple of the humanoid count.
        //  If advances were introduced after a previous solve, this may no longer be true,
        //  so move the state forward to the start of a tick and number from there.
        uint64_t rebase = 0;
        if (slots_known){
            rebase = (best->advance - config.slots[best->stream]) % config.humanoids;
        }
        Xorshift128 rebased(base_state);
        rebased.advance(rebase);

        ret.state = rebased.state();
        ret.clock.anchor_advance = best->advance - rebase;
        if (slots_known){
            //  Re-anchoring expects the anchor on its slot.
            ret.clock.anchor_advance = best->advance - config.slots[best->stream] - rebase
                + config.slots[reanchor_stream];
        }
        ret.clock.anchor_time = best->time;
        ret.clock.tick_seconds = config.tick_seconds;
        ret.clock.press_delay_seconds = config.press_delay_seconds;
        ret.clock.humanoids = config.humanoids;
        ret.events = events;
        ret.thresholds = thresholds;
        ret.slots = config.slots;
        ret.anchor_stream = reanchor_stream;
        ret.success = true;

        env.log("Blink thresholds: " + threshold_report(watchers, thresholds, threshold_stats) + ".");
        env.log("Chains: " + describe_chains() + ".", COLOR_BLUE);
        env.log(
            "Placed against the known state using " + watchers[best->stream]->label()
            + "'s last " + std::to_string(want[best->stream]) + " blinks: advance "
            + std::to_string(best->advance)
            + (report.empty() ? std::string(".") : ", eyes agree within " + report + " tick(s).")
            + (rebase != 0 ? " Ticks don't start on a multiple of the humanoid count here, so"
                " advances are now counted from " + std::to_string(rebase) + " past the known state."
                : ""),
            COLOR_BLUE
        );
        finish("placed");
        return ret;
    }
}


//  The last few blinks of a stream.
struct BlinkChain{
    std::vector<uint32_t> intervals;    //  ticks between blinks
    uint64_t span_ticks = 0;            //  from the first blink to the last
    WallClock first_time;
    WallClock newest_time;              //  the last blink, as measured
    WallClock last_time;                //  the last blink, averaged over all of them
};

//  False if there are too few blinks, or two of them share a tick.
static bool last_blink_chain(
    const std::vector<BlinkEvent>& stream, size_t blinks, double tick_seconds,
    WallClock origin, BlinkChain& chain
){
    if (blinks < 2 || stream.size() < blinks){
        return false;
    }
    size_t first = stream.size() - blinks;

    auto time_of = [&](double seconds){
        return origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(seconds)
        );
    };

    chain = BlinkChain();
    for (size_t c = first + 1; c < stream.size(); c++){
        double gap = (stream[c].seconds - stream[c - 1].seconds) / tick_seconds;
        long long ticks = std::llround(gap);
        if (ticks < 1){
            //  Two events on one tick means the grouping is wrong
            return false;
        }
        chain.intervals.emplace_back((uint32_t)ticks);
        chain.span_ticks += (uint64_t)ticks;
    }

    double ticks_to_last = (double)chain.span_ticks;
    double sum_seconds = stream[first].seconds + ticks_to_last * tick_seconds;
    for (size_t c = first + 1; c < stream.size(); c++){
        ticks_to_last -= chain.intervals[c - first - 1];
        sum_seconds += stream[c].seconds + ticks_to_last * tick_seconds;
    }
    chain.first_time = time_of(stream[first].seconds);
    chain.newest_time = time_of(stream.back().seconds);
    chain.last_time = time_of(sum_seconds / (double)blinks);
    return true;
}


enum class ReanchorResult{
    Anchored,
    Inconclusive,   //  not enough blinks, or they fit several places
    Mismatch,       //  the blinks don't fit the clock
};

//  re-derive the newest blink's advance from the recovered state
static ReanchorResult reanchor_absolute(
    const BlinkRecovery& recovery,
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    const BlinkRecoveryConfig& config,
    AdvanceClock& clock,
    Logger& logger,
    std::string& mismatch
){
    BlinkChain chain;
    if (recovery.anchor_stream >= streams.size() || !last_blink_chain(
        streams[recovery.anchor_stream], config.reanchor_blinks, clock.tick_seconds, origin, chain
    )){
        return ReanchorResult::Inconclusive;
    }

    ReidentifyRequest request;
    request.base_state = recovery.state;
    request.humanoids = clock.humanoids;
    request.method = ReidentifyMethod::Intervals;
    request.intervals = chain.intervals;

    uint64_t estimate = clock.advance_at(chain.first_time);
    request.search_min = estimate > config.reanchor_search_radius
        ? estimate - config.reanchor_search_radius
        : 0;
    request.search_max = estimate + config.reanchor_search_radius;

    ReidentifyResult result = reidentify_advances(request);
    if (!result.success){
        mismatch = result.failure_reason;
        return result.ambiguous ? ReanchorResult::Inconclusive : ReanchorResult::Mismatch;
    }

    //  The watched eye always rolls at the same place in each tick.
    //  Anywhere else, the state moved, or the blinks fit another character's rolls.
    if (clock.humanoids > 1
        && result.advances_to_last_blink % clock.humanoids != clock.anchor_advance % clock.humanoids
    ){
        mismatch = "They fit advance " + std::to_string(result.advances_to_last_blink)
            + ", which is not at the watched eye's place in the tick.";
        return ReanchorResult::Mismatch;
    }

    //  How far the clock had drifted
    double drift_seconds = std::chrono::duration_cast<std::chrono::duration<double>>(
        chain.last_time - clock.time_of_advance(result.advances_to_last_blink)
    ).count();

    //  the clock drifts by well under a tenth of a second between re-anchors
    if (std::abs(drift_seconds) > config.max_reanchor_drift_seconds){
        mismatch = "They fit advance " + std::to_string(result.advances_to_last_blink)
            + ", but that would move the clock " + tostr_fixed(drift_seconds, 3)
            + "s, more than drift can explain.";
        return ReanchorResult::Mismatch;
    }

    clock.anchor_advance = result.advances_to_last_blink;
    clock.anchor_time = chain.last_time;

    std::string note = "Re-anchored at advance " + std::to_string(clock.anchor_advance)
        + ", " + tostr_fixed(drift_seconds, 3) + "s off the previous estimate.";
    logger.log(note, std::abs(drift_seconds) >= 0.1 ? COLOR_ORANGE : COLOR_BLUE);
    return ReanchorResult::Anchored;
}


//  Where the newest blinks put the state, when they don't fit the clock.
struct MovedState{
    int64_t shift = 0;      //  advances past where the clock puts it
    uint64_t advance = 0;   //  of the newest blink
    WallClock time;         //  of the newest blink, averaged over the chain
    WallClock newest;       //  of the newest blink, as measured
};

//  Look for the state at any place in the tick, close to where the clock puts it.
//  Extra advances don't move the ticks in time, so the blinks must still fall on the clock's ticks.
static bool find_moved_state(
    const BlinkRecovery& recovery,
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    const BlinkRecoveryConfig& config,
    MovedState& moved
){
    const AdvanceClock& clock = recovery.clock;
    BlinkChain chain;
    if (recovery.anchor_stream >= streams.size() || !last_blink_chain(
        streams[recovery.anchor_stream], config.moved_blinks, clock.tick_seconds, origin, chain
    )){
        return false;
    }

    double ticks_since_anchor = std::chrono::duration_cast<std::chrono::duration<double>>(
        chain.last_time - clock.anchor_time
    ).count() / clock.tick_seconds;
    long long ticks = std::llround(ticks_since_anchor);
    double off_seconds = (ticks_since_anchor - (double)ticks) * clock.tick_seconds;
    if (std::abs(off_seconds) > config.max_reanchor_drift_seconds){
        return false;
    }

    //  Where the clock puts the chain's blinks.
    int64_t humanoids = clock.humanoids;
    int64_t expected_last = (int64_t)clock.anchor_advance + (int64_t)ticks * humanoids;
    int64_t expected_first = expected_last - (int64_t)chain.span_ticks * humanoids;
    int64_t radius = (int64_t)config.moved_search_radius;
    if (expected_first < 0){
        return false;
    }

    ReidentifyRequest request;
    request.base_state = recovery.state;
    request.humanoids = clock.humanoids;
    request.method = ReidentifyMethod::Intervals;
    request.intervals = chain.intervals;
    request.search_min = (uint64_t)std::max<int64_t>(0, expected_first - radius);
    request.search_max = (uint64_t)(expected_first + radius);
    ReidentifyResult result = reidentify_advances(request);
    if (!result.success){
        return false;
    }

    moved.shift = (int64_t)result.advances_to_last_blink - expected_last;
    moved.advance = result.advances_to_last_blink;
    moved.time = chain.last_time;
    moved.newest = chain.newest_time;
    return true;
}

//  Renumber the state so that ticks start on a multiple of the humanoid count again.
//  Returns where the new numbering starts, counted in the old numbering.
static uint64_t apply_moved_state(BlinkRecovery& recovery, const MovedState& moved){
    int64_t humanoids = recovery.clock.humanoids;
    uint64_t new_base = (uint64_t)((moved.shift % humanoids + humanoids) % humanoids);

    Xorshift128 rng(recovery.state);
    rng.advance(new_base);
    recovery.state = rng.state();
    recovery.clock.anchor_advance = moved.advance - new_base;
    recovery.clock.anchor_time = moved.time;
    return new_base;
}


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
){
    AdvanceClock& clock = recovery.clock;
    WallClock next_nudge = current_time() + config.keep_awake_interval;

    const uint64_t entry_advance = clock.anchor_advance;
    const WallClock entry_time = clock.anchor_time;
    size_t reanchors = 0;
    //  Set while the blinks don't fit the clock.
    bool mismatched = false;
    //  A new place for the state, until a later blink agrees with it.
    bool have_pending = false;
    MovedState pending;
    WallClock next_reanchor = current_time();
    BlinkLogger blink_log(watchers.size());

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    while (true){
        //  Recomputed every pass, because re-anchoring is exactly what changes it.
        WallClock leave_at = clock.time_of_advance(press_advance)
            - std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(lead_seconds)
            );
        //  the press is timed off this anchor, so this is the most valuable check
        bool leaving = current_time() >= leave_at;
        if (!leaving){
            subcontext.wait_until(std::min({
                leave_at, next_reanchor, current_time() + config.poll_interval
            }));
            keep_awake_if_due(context, next_nudge, config.keep_awake_interval);
        }

        if (!leaving && current_time() < next_reanchor){
            continue;
        }

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (collect_blink_matches(watchers, matches, origin)){
            WallClock keep_from = current_time() - config.blink_retention;
            for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
                watcher->discard_before(keep_from);
            }
            std::vector<std::vector<BlinkEvent>> streams =
                build_blink_streams(matches, recovery.thresholds, origin);
            blink_log.log_new(env.logger(), watchers, streams, origin);
            std::string mismatch;
            switch (reanchor_absolute(recovery, streams, origin, config, clock, env.logger(), mismatch)){
            case ReanchorResult::Anchored:
                display.set_advances(clock.anchor_advance);
                reanchors++;
                mismatched = false;
                have_pending = false;
                break;
            case ReanchorResult::Inconclusive:
                break;
            case ReanchorResult::Mismatch:
                if (!mismatched){
                    env.log("The newest blinks don't fit the clock. " + mismatch
                        + " Checking whether the state moved.", COLOR_ORANGE);
                }
                mismatched = true;
                break;
            }

            if (mismatched){
                MovedState found;
                if (!find_moved_state(recovery, streams, origin, config, found) || found.shift == 0){
                    have_pending = false;
                }else if (!have_pending || found.shift != pending.shift){
                    env.log("The newest blinks fit " + std::to_string(found.shift)
                        + " advance(s) past the clock. Waiting for another blink to confirm it.",
                        COLOR_ORANGE);
                    have_pending = true;
                    pending = found;
                }else if (found.newest - pending.newest > 500ms){
                    //  A later blink agrees.
                    HoldResult result;
                    result.outcome = HoldOutcome::StateMoved;
                    result.new_base = apply_moved_state(recovery, found);
                    env.log("The state moved by " + std::to_string(found.shift)
                        + " advance(s) while waiting. Advances are now counted from "
                        + std::to_string(result.new_base) + " past the known state, and the newest "
                        "blink is advance " + std::to_string(clock.anchor_advance) + ".", COLOR_ORANGE);
                    return result;
                }
            }
        }
        next_reanchor = current_time()
            + (mismatched ? config.moved_check_interval : config.reanchor_interval);

        if (!leaving){
            continue;
        }
        if (current_time() < clock.time_of_advance(press_advance)
            - std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(lead_seconds)
            )
        ){
            continue;
        }

        HoldResult result;
        if (mismatched){
            env.log("The newest blinks still don't fit the clock, so the press is timed by the "
                "last good re-anchor.", COLOR_ORANGE);
            result.outcome = HoldOutcome::ReadyUnconfirmed;
        }
        if (reanchors == 0){
            env.log("Held without re-anchoring: the clock is still the one the "
                "recovery produced.", COLOR_BLUE);
            return result;
        }
        int64_t moved = (int64_t)clock.anchor_advance - (int64_t)entry_advance;
        double seconds = std::chrono::duration_cast<std::chrono::duration<double>>(
            clock.anchor_time - entry_time
        ).count();
        std::string note = "Re-anchored " + std::to_string(reanchors) + " time(s) over "
            + tostr_fixed(seconds, 1) + "s, moving the anchor "
            + std::to_string(moved) + " advance(s)";
        if (moved > 0 && clock.humanoids != 0){
            double implied = seconds / ((double)moved / (double)clock.humanoids);
            note += ": implied tick " + tostr_fixed(implied, 5)
                + "s against the " + tostr_fixed(clock.tick_seconds, 5)
                + "s used (" + tostr_fixed(100 * (implied / clock.tick_seconds - 1), 3) + "%)";
        }
        env.log(note + ".", COLOR_BLUE);
        return result;
    }
}




}
}
}
