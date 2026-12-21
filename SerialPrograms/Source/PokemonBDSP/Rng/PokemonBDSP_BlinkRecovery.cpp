/*  BDSP Blink Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeLocator.h"
#include "PokemonBDSP_BlinkRecoveryRecord.h"
#include "PokemonBDSP_StateReidentifier.h"
#include "PokemonBDSP_StateSolver.h"
#include "PokemonBDSP_BlinkRecovery.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


BlinkRecoveryConfig::BlinkRecoveryConfig()
    : tick_seconds(GameSettings::instance().BLINK_TICK_SECONDS)
    , press_delay_seconds(GameSettings::instance().press_delay_seconds())
{}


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
    size_t frames = 0;
    size_t filtered_out = 0;
    size_t unsteady = 0;
    while (current_time() < deadline){
        pbf_wait(context, 250ms);
        context.wait_for_all_requests();

        VideoSnapshot frame = env.console.video().snapshot();
        frames++;
        if (!frame || (config.frame_filter && !config.frame_filter(frame))){
            filtered_out++;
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
            unsteady++;
            streak = 0;
            continue;
        }
        if (++streak >= config.required_streak){
            env.log("Characters in position.");
            return true;
        }
    }
    env.log("Not settled yet; best worst-eye steadiness was " + tostr_default(best_seen)
        + ". Of " + std::to_string(frames) + " frames, " + std::to_string(filtered_out)
        + " did not show the scene and " + std::to_string(unsteady) + " were below "
        + tostr_default(config.minimum_steadiness) + ".");
    return false;
}

bool wait_for_blink_scene(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    const BlinkSceneConfig& config,
    const std::string& scene_name
){
    //  Show where each eye is checked, so it can be seen while waiting.
    std::vector<std::unique_ptr<OverlayBoxScope>> showing;
    for (const BdspEyeTemplate& setup : setups){
        showing.emplace_back(std::make_unique<OverlayBoxScope>(
            env.console.overlay(), COLOR_YELLOW, setup.search_box, "Waiting on " + setup.label
        ));
    }

    //  Recover from possible dropped button presses
    for (size_t attempt = 0; attempt < config.press_retries; attempt++){
        bool filter_seen = false;
        if (blink_scene_ready(env, context, setups, config, filter_seen)){
            return true;
        }
        if (config.frame_filter && filter_seen){
            env.log(scene_name + " reached but not still yet. Waiting again.", COLOR_ORANGE);
            continue;
        }
        env.log(scene_name + " not reached. Pressing again.", COLOR_ORANGE);
        if (config.retry_press){
            config.retry_press(context);
        }else{
            pbf_press_button(context, config.retry_button, 100ms, 1200ms);
        }
        context.wait_for_all_requests();
    }
    env.log(scene_name + " never reached.", COLOR_RED);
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
        //  A try can miss when the few blinks it sees happen to fall in different places.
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


//  Each watcher's samples, and the time of the earliest.
//  False if a watcher has none yet.
static bool collect_blink_matches(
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
            event.seconds -= 0.08;
        }
        streams.emplace_back(std::move(stream));
    }
    return streams;
}

//  If enough samples have been collected,
//  drop old ones in case a misread is preventing a solution.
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

//  Each watcher's threshold, for the log.
static std::string threshold_report(
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const std::vector<double>& thresholds
){
    std::string report;
    for (size_t w = 0; w < watchers.size(); w++){
        report += (report.empty() ? "" : ", ") + watchers[w]->label() + " " + tostr_fixed(thresholds[w], 3);
    }
    return report;
}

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
static size_t summarize_streams(const std::vector<std::vector<BlinkEvent>>& streams, size_t& longest){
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

BlinkReader::BlinkReader(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    const BlinkRecoveryConfig& config,
    std::vector<double> thresholds
)
    : m_env(env)
    , m_context(context)
    , m_watchers(watchers)
    , m_config(config)
    , m_next_nudge(current_time() + config.keep_awake_interval)
    , m_thresholds(std::move(thresholds))
    , m_threshold_stats(watchers.size())
    , m_newest_blink(watchers.size(), WallClock::min())
    , m_last_logged(watchers.size(), WallClock::min())
    , m_logged_count(watchers.size(), 0)
    , m_subcontext(static_cast<CancellableScope&>(context))
    , m_session(m_subcontext, env.console, callbacks)
{
    if (m_thresholds.size() != watchers.size()){
        m_thresholds.assign(watchers.size(), -1);
    }
}

void BlinkReader::wait(WallClock until){
    m_subcontext.wait_until(std::min(until, current_time() + m_config.poll_interval));
    keep_awake_if_due(m_context, m_next_nudge, m_config.keep_awake_interval);
}

BlinkReader::Status BlinkReader::read(){
    std::vector<std::vector<BlinkMatchSample>> matches;
    if (!collect_blink_matches(m_watchers, matches, m_origin)){
        return Status::NoSamples;
    }
    if (!set_thresholds(matches, m_thresholds, m_threshold_stats)){
        return Status::NoThreshold;
    }
    m_streams = build_blink_streams(matches, m_thresholds, m_origin);
    return Status::Ready;
}

bool BlinkReader::any_new_blinks(){
    bool fresh = false;
    for (size_t w = 0; w < m_streams.size(); w++){
        if (m_streams[w].empty()){
            continue;
        }
        WallClock newest = m_origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(m_streams[w].back().seconds)
        );
        if (newest > m_newest_blink[w] + std::chrono::seconds(1)){
            fresh = true;
        }
        m_newest_blink[w] = std::max(m_newest_blink[w], newest);
    }
    return fresh;
}

void BlinkReader::log_new_blinks(){
    //  A blink's time moves a little each time the streams are rebuilt,
    //  so anything this close to the last one logged is that same blink.
    const WallDuration SAME_BLINK = 300ms;
    WallClock settled = current_time() - 800ms;
    for (size_t w = 0; w < m_streams.size(); w++){
        for (const BlinkEvent& event : m_streams[w]){
            WallClock when = m_origin + std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(event.seconds)
            );
            if (when > settled || when <= m_last_logged[w] + SAME_BLINK){
                continue;
            }
            m_logged_count[w]++;
            std::string text = m_watchers[w]->label() + " blink " + std::to_string(m_logged_count[w])
                + ": " + (event.type == BlinkType::Double ? "double" : "single");
            if (m_last_logged[w] != WallClock::min()){
                double gap = std::chrono::duration<double>(when - m_last_logged[w]).count();
                text += ", " + tostr_fixed(gap, 2) + "s after the last";
            }
            m_env.log(text + ".");
            m_last_logged[w] = when;
        }
    }
}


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


    bool reported_thresholds = false;

    bool have_candidate = false;
    Xorshift128State candidate;
    size_t candidate_events = 0;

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

    BlinkReader reader(env, context, watchers, callbacks, config);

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
        reader.wait();
        BlinkReader::Status status = reader.read();
        if (status == BlinkReader::Status::NoSamples){
            continue;
        }
        const std::vector<double>& thresholds = reader.thresholds();
        if (status == BlinkReader::Status::NoThreshold){
            WallDuration waited = current_time() - threshold_start;
            bool noisy = config.give_up_if_noisy && waited > config.noisy_timeout
                && too_noisy(thresholds, reader.threshold_stats(), config.noisy_threshold);
            if (noisy || waited > config.threshold_timeout){
                Seconds limit = noisy ? config.noisy_timeout : config.threshold_timeout;
                ret.no_threshold = true;
                ret.failure_reason = "no blink threshold could be set in "
                    + std::to_string(limit.count()) + " seconds, so the eye box is probably not on the eye";
                finish("failed");
                return ret;
            }
            display.set_note("Determining blink threshold...");
            continue;
        }
        if (!reported_thresholds){
            reported_thresholds = true;
            env.log("Blink thresholds: " + threshold_report(watchers, thresholds) + ".");
        }
        const std::vector<std::vector<BlinkEvent>>& streams = reader.streams();
        WallClock origin = reader.origin();
        reader.log_new_blinks();

        size_t longest = 0;
        size_t events = summarize_streams(streams, longest);
        display.set_progress(events, config.min_rolls_to_try + config.confirmation_events);

        //  don't trim if there is a candidate (the solution is pinned to the earliest blink)
        if (!have_candidate){
            trim_to_window(watchers, streams, origin, config.window_events / streams.size());
        }

        //  the count doesn't change once the window is full, so growth is the signal
        if (!reader.any_new_blinks()){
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
            if (have_candidate && failed_solves >= config.max_failed_with_candidate){
                candidate_drops++;
                if (candidate_drops >= config.max_candidate_drops){
                    ret.failure_reason = "every state solved was contradicted by later blinks";
                    finish("failed");
                    return ret;
                }
                env.log("The provisional state stopped fitting. Dropping it.", COLOR_ORANGE);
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
            env.log("Missed blink at advance " + std::to_string(*solved.missed_blink_advance) + ".", COLOR_ORANGE);
        }
        if (!have_candidate){
            env.log("Provisional state " + solved.state.to_string() + " with "
                + std::to_string(winning_count) + " humanoid(s). Confirming.");
            humanoids = winning_count;
            have_candidate = true;
            candidate = solved.state;
            candidate_slots = winning_slots;
            ever_candidate = true;
            candidate_events = events;
            continue;
        }
        if (solved.state != candidate){
            env.log("The provisional state changed. Confirming again.", COLOR_ORANGE);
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
            ret.failure_reason = "no blink could anchor the clock";
            finish("failed");
            return ret;
        }
        //  Re-anchoring reads the watcher with the deepest blinks
        size_t newest_stream = anchor_stream;
        for (size_t w = 0; w < reader.threshold_stats().size(); w++){
            if (reader.threshold_stats()[w].typical_depth > reader.threshold_stats()[anchor_stream].typical_depth){
                anchor_stream = w;
            }
        }
        //  Every character rolls at the same moment, so anchor on that watcher's roll in the same tick.
        //  Re-anchoring expects the anchor to be on its slot.
        anchor_advance = anchor_advance + winning_slots[anchor_stream] - winning_slots[newest_stream];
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

    //  Blinks used per eye.
    //  Grown per eye while that eye's pattern fits several places:
    //  growing it for every eye could push another past what it can still match.
    std::vector<size_t> want(watchers.size(), config.reidentify_blinks);

    WallClock deadline = current_time() + config.reidentify_timeout;

    std::string last_failure;
    bool no_threshold = false;
    bool reported_disagreement = false;
    bool reported_withheld = false;
    bool reported_unverified = false;

    struct Placement{
        size_t stream;
        uint64_t advance;       //  advance of the chain's last blink
        WallClock time;         //  when that last blink was seen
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

    BlinkReader reader(env, context, watchers, callbacks, config);

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = no_threshold
                ? "no blink threshold could be set"
                : last_failure.empty()
                ? "no blinks arrived to place against the known state"
                : last_failure;
            finish("failed");
            return ret;
        }
        reader.wait();
        BlinkReader::Status status = reader.read();
        if (status == BlinkReader::Status::NoSamples){
            continue;
        }
        no_threshold = status == BlinkReader::Status::NoThreshold;
        if (no_threshold){
            display.set_note("Determining blink threshold...");
            continue;
        }
        const std::vector<double>& thresholds = reader.thresholds();
        const std::vector<std::vector<BlinkEvent>>& streams = reader.streams();
        WallClock origin = reader.origin();
        reader.log_new_blinks();

        size_t longest = 0;
        size_t events = summarize_streams(streams, longest);
        size_t wanted_total = 0;
        bool any_ready = false;
        for (size_t w = 0; w < streams.size(); w++){
            wanted_total += want[w];
            any_ready = any_ready || streams[w].size() >= want[w];
        }
        display.set_progress(events, wanted_total);

        if (!reader.any_new_blinks() || !any_ready){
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

            Placement placed{
                w, found.advances_to_last_blink,
                origin + std::chrono::duration_cast<WallDuration>(
                    std::chrono::duration<double>(stream.back().seconds)
                ),
                current_time()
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

        //  Each placed advance is first moved back to its tick's first roll using the eye's slot
        //  A tick can start on an advance that is not a multiple of the number of blinking NPCs
        bool slots_known = config.slots.size() == watchers.size();
        bool agree = true;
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
                double placed = (double)(start_b - start_a) / config.humanoids;
                if (std::abs(placed - predicted) > config.reidentify_agreement_ticks){
                    agree = false;
                }
            }
        }

        if (placements.size() < config.reidentify_min_eyes){
            last_failure = "only " + watchers[placements[0].stream]->label() + " could place the state";
            if (!reported_withheld){
                reported_withheld = true;
                env.log("Placement withheld: " + last_failure + ".", COLOR_ORANGE);
            }
            continue;
        }
        if (!agree){
            last_failure = "the eyes disagree about where the state is";
            if (!reported_disagreement){
                reported_disagreement = true;
                env.log("Placement rejected: " + last_failure + ".", COLOR_ORANGE);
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
        for (size_t w = 0; w < reader.threshold_stats().size(); w++){
            if (reader.threshold_stats()[w].typical_depth > reader.threshold_stats()[reanchor_stream].typical_depth){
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

        env.log("Blink thresholds: " + threshold_report(watchers, thresholds) + ".");
        env.log("Placed against the known state at advance " + std::to_string(best->advance) + ".", COLOR_BLUE);
        finish("placed");
        return ret;
    }
}


WallClock PokemonSceneRecovery::tick_time(uint64_t tick) const{
    return tick_zero + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>((double)tick * model.tick_seconds)
    );
}

uint64_t PokemonSceneRecovery::lowest_next_advance() const{
    uint64_t ret = UINT64_MAX;
    for (const PokemonSceneGuess& guess : guesses){
        ret = std::min(ret, guess.next_advance);
    }
    return guesses.empty() ? 0 : ret;
}

uint64_t PokemonSceneRecovery::highest_next_advance() const{
    uint64_t ret = 0;
    for (const PokemonSceneGuess& guess : guesses){
        ret = std::max(ret, guess.next_advance);
    }
    return ret;
}

double PokemonSceneRecovery::advance_estimate(WallClock time) const{
    if (guesses.empty()){
        return 0;
    }
    double total = 0;
    for (const PokemonSceneGuess& guess : guesses){
        total += (double)guess.next_advance;
    }
    //  The guesses have all stepped through the same ticks.
    double seconds = std::chrono::duration<double>(time - tick_time(guesses[0].next_tick)).count();
    return total / (double)guesses.size() + seconds * model.advances_per_second();
}

uint64_t PokemonSceneRecovery::tick_after(WallClock time) const{
    if (time <= tick_zero || !(model.tick_seconds > 0)){
        return 0;
    }
    double elapsed = std::chrono::duration<double>(time - tick_zero).count();
    return (uint64_t)std::ceil(elapsed / model.tick_seconds);
}


//  Each eye's blinks, as ticks counted from "tick_zero".
//  Blinks before tick 0 are left out.
//  Returns false if two of an eye's blinks land on one tick.
bool scene_eyes(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    WallClock origin,
    WallClock tick_zero,
    double tick_seconds,
    std::vector<PokemonSceneEye>& eyes,
    uint64_t& ticks
){
    eyes.clear();
    ticks = 0;
    double zero = std::chrono::duration<double>(tick_zero - origin).count();
    for (size_t s = 0; s < streams.size(); s++){
        PokemonSceneEye eye;
        eye.slot = s < slots.size() ? slots[s] : 0;
        for (const BlinkEvent& event : streams[s]){
            double position = (event.seconds - zero) / tick_seconds;
            if (position < -0.5){
                continue;
            }
            uint64_t tick = (uint64_t)std::llround(std::max(position, 0.0));
            if (!eye.blink_ticks.empty() && tick <= eye.blink_ticks.back()){
                return false;
            }
            eye.blink_ticks.emplace_back(tick);
        }
        if (!eye.blink_ticks.empty()){
            ticks = std::max(ticks, eye.blink_ticks.back() + 1);
        }
        eyes.emplace_back(std::move(eye));
    }
    return true;
}

//  Seconds after the origin to tick 0: the first blink, moved to fit every blink's tick best.
//  Fits a straight line through each blink's time against its tick number.
//  Every blink counts by where it sits over the whole span, so one more blink barely moves the result.
//  "tick_seconds" is the length so far, used to give each blink its tick number.
static double refine_tick_seconds(const std::vector<std::vector<BlinkEvent>>& streams, double tick_seconds){
    std::vector<double> times;
    for (const std::vector<BlinkEvent>& stream : streams){
        for (const BlinkEvent& event : stream){
            times.emplace_back(event.seconds);
        }
    }
    if (times.size() < 3){
        return tick_seconds;
    }
    double first = *std::min_element(times.begin(), times.end());
    double zero = first;
    double length = tick_seconds;
    for (int pass = 0; pass < 5; pass++){
        std::vector<double> ticks;
        double mean_tick = 0;
        double mean_time = 0;
        for (double t : times){
            ticks.emplace_back(std::round((t - zero) / length));
            mean_tick += ticks.back();
            mean_time += t;
        }
        mean_tick /= (double)times.size();
        mean_time /= (double)times.size();
        double spread = 0;
        double together = 0;
        for (size_t c = 0; c < times.size(); c++){
            spread += (ticks[c] - mean_tick) * (ticks[c] - mean_tick);
            together += (ticks[c] - mean_tick) * (times[c] - mean_time);
        }
        if (spread == 0){
            return tick_seconds;
        }
        length = together / spread;
        zero = mean_time - length * mean_tick;
    }
    //  Blinks too few or too close together can give a length far off. The rough one is kept then.
    if (!(std::abs(length - tick_seconds) < 0.01)){
        return tick_seconds;
    }
    return length;
}


double fit_tick_zero(const std::vector<std::vector<BlinkEvent>>& streams, double tick_seconds){
    double first = 0;
    bool any = false;
    for (const std::vector<BlinkEvent>& stream : streams){
        if (!stream.empty()){
            first = any ? std::min(first, stream[0].seconds) : stream[0].seconds;
            any = true;
        }
    }
    double total = 0;
    size_t count = 0;
    for (const std::vector<BlinkEvent>& stream : streams){
        for (const BlinkEvent& event : stream){
            double offset = event.seconds - first;
            total += offset - std::round(offset / tick_seconds) * tick_seconds;
            count++;
        }
    }
    return count == 0 ? first : first + total / (double)count;
}


PokemonSceneRecovery reidentify_pokemon_scene(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const PokemonBlinkSceneModel& model,
    const Xorshift128State& base_state,
    uint64_t search_min,
    uint64_t search_max
){
    PokemonSceneRecovery ret;
    ret.base_state = base_state;
    ret.model = model;
    ret.search_min = search_min;
    ret.search_max = search_max;
    ret.slots = config.slots.size() == watchers.size()
        ? config.slots
        : std::vector<uint8_t>(watchers.size(), 0);

    if (model.humanoids == 0 || watchers.empty()){
        ret.failure_reason = "there is no humanoid eye to watch";
        return ret;
    }

    std::vector<double> thresholds(watchers.size(), -1);
    std::vector<BlinkThresholdStats> threshold_stats(watchers.size());
    std::vector<WallClock> newest_blink(watchers.size(), WallClock::min());
    BlinkLogger blink_log(watchers.size());

    ret.next_nudge = current_time() + config.keep_awake_interval;
    WallClock deadline = current_time() + config.pokemon_scene_timeout;

    std::string last_failure;
    std::string no_threshold;   //  set while there is no blink threshold

    ret.record_folder = start_recovery_record(env, watchers);

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = !no_threshold.empty()
                ? "no blink threshold could be set (" + no_threshold + ")"
                : last_failure.empty()
                ? "no blinks arrived to place against the known state"
                : last_failure;
            ret.thresholds = thresholds;
            save_pokemon_scene_record(env, watchers, ret, "failed");
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);

        keep_awake_if_due(context, ret.next_nudge, config.keep_awake_interval);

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
        display.set_progress(events, config.pokemon_scene_min_blinks);

        if (!any_new_blinks(streams, origin, newest_blink)
            || streams[longest].size() < config.pokemon_scene_min_blinks
        ){
            continue;
        }

        TickFit fit = fit_tick_period(streams[longest]);
        if (!(fit.period_seconds > 0)){
            continue;
        }

        WallClock tick_zero = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(fit_tick_zero(streams, fit.period_seconds))
        );

        PokemonSceneRequest request;
        request.base_state = base_state;
        request.search_min = search_min;
        request.search_max = search_max;
        request.model = model;
        request.model.tick_seconds = fit.period_seconds;
        if (!scene_eyes(streams, ret.slots, origin, tick_zero, fit.period_seconds, request.eyes, request.ticks)){
            last_failure = "two blinks were read on one tick";
            continue;
        }

        PokemonSceneResult found = reidentify_with_pokemon(request);
        if (!found.success){
            last_failure = found.failure_reason;
            env.log(
                "Placing with " + std::to_string(events) + " blinks over "
                + std::to_string(request.ticks) + " ticks: " + found.failure_reason,
                COLOR_ORANGE
            );
            //  A misread blink stops every placement from fitting.
            //  Start again from the newest blinks, so an old misread drops out.
            if (!found.ambiguous){
                trim_to_window(watchers, streams, origin, config.pokemon_scene_min_blinks);
            }
            continue;
        }

        ret.success = true;
        ret.model = request.model;
        ret.tick_zero = tick_zero;
        ret.ticks = request.ticks;
        ret.guesses = std::move(found.guesses);
        ret.thresholds = thresholds;
        if (found.merged_starts > 1){
            env.log(
                std::to_string(found.merged_starts) + " starts next to each other fit the blinks, "
                "but they reach the same advances, so they are followed as one place."
            );
        }

        env.log("Blink thresholds: " + threshold_report(watchers, thresholds, threshold_stats) + ".");
        env.log(
            "Placed against the known state with " + std::to_string(events) + " blinks over "
            + std::to_string(ret.ticks) + " ticks: tick 0 starts on advance "
            + std::to_string(ret.guesses[0].first_advance) + ". "
            + std::to_string(ret.guesses.size()) + " guess(es) about the Pokemon's timing remain."
            + " Tick length " + tostr_fixed(ret.model.tick_seconds, 4) + "s.",
            COLOR_BLUE
        );
        return ret;
    }
}


//  Leave out blinks read while the eye was not watched.
static void drop_unwatched_blinks(
    std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    const std::vector<std::pair<WallClock, WallClock>>& unwatched
){
    if (unwatched.empty()){
        return;
    }
    for (std::vector<BlinkEvent>& stream : streams){
        std::vector<BlinkEvent> kept;
        for (const BlinkEvent& event : stream){
            WallClock time = origin + std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(event.seconds)
            );
            bool hidden = false;
            for (const std::pair<WallClock, WallClock>& span : unwatched){
                hidden = hidden || (span.first <= time && time <= span.second);
            }
            if (!hidden){
                kept.emplace_back(event);
            }
        }
        stream.swap(kept);
    }
}

//  The ticks within half a tick of a time the eye was not watched.
static std::vector<PokemonSceneUnwatched> unwatched_ticks(
    const std::vector<std::pair<WallClock, WallClock>>& unwatched,
    WallClock tick_zero, double tick_seconds, uint64_t ticks
){
    std::vector<PokemonSceneUnwatched> out;
    for (const std::pair<WallClock, WallClock>& span : unwatched){
        double from = std::chrono::duration<double>(span.first - tick_zero).count() / tick_seconds - 0.5;
        double to = std::chrono::duration<double>(span.second - tick_zero).count() / tick_seconds + 0.5;
        if (to < 0 || ticks == 0){
            continue;
        }
        PokemonSceneUnwatched ticks_span;
        ticks_span.first = (uint64_t)std::ceil(std::max(from, 0.0));
        ticks_span.last = std::min<uint64_t>((uint64_t)std::floor(to), ticks - 1);
        if (ticks_span.first <= ticks_span.last){
            out.emplace_back(ticks_span);
        }
    }
    return out;
}


//  Move the blinks from "shift_from" on by how far they are off the ticks on average.
//  Returns how far they were moved.
static double shift_blinks_after(
    std::vector<std::vector<BlinkEvent>>& streams,
    double shift_from, double zero_seconds, double tick_seconds
){
    double total = 0;
    size_t count = 0;
    for (const std::vector<BlinkEvent>& stream : streams){
        for (const BlinkEvent& event : stream){
            if (event.seconds >= shift_from){
                double offset = event.seconds - zero_seconds;
                total += offset - std::round(offset / tick_seconds) * tick_seconds;
                count++;
            }
        }
    }
    double shift = count == 0 ? 0 : total / (double)count;
    for (std::vector<BlinkEvent>& stream : streams){
        for (BlinkEvent& event : stream){
            if (event.seconds >= shift_from){
                event.seconds -= shift;
            }
        }
    }
    return shift;
}

static std::string rolls_text(const PokemonSceneExtraRolls& rolls){
    std::string text = std::to_string(rolls.least);
    if (rolls.most > rolls.least){
        text += " to " + std::to_string(rolls.most);
    }
    if (rolls.none_chance > 0){
        text += ", or none";
    }
    return text;
}

//  A misread blink can settle the interaction's rolls on the wrong count.
//  If the blinks stop fitting after that, count them as at first again.
static void recount_interaction(
    SingleSwitchProgramEnvironment& env, const PokemonSceneRecovery& scene,
    PokemonSceneRequest& request, PokemonSceneResult& found
){
    if (scene.interaction_index >= request.model.extra_rolls.size()){
        return;
    }
    const PokemonSceneExtraRolls& now = request.model.extra_rolls[scene.interaction_index];
    const PokemonSceneExtraRolls& counted = scene.interaction_counted;
    if (now.least == counted.least && now.most == counted.most && now.none_chance == counted.none_chance){
        return;
    }
    PokemonSceneRequest recounted = request;
    recounted.model.extra_rolls[scene.interaction_index] = counted;
    PokemonSceneResult retry = reidentify_with_pokemon(recounted);
    if (!retry.success){
        return;
    }
    env.log(
        "Tick " + std::to_string(request.ticks - 1) + ": the blinks no longer fit "
        + rolls_text(now) + " roll(s) added by the interaction. Counting "
        + rolls_text(counted) + " again, until the blinks settle it.",
        COLOR_ORANGE
    );
    request = std::move(recounted);
    found = std::move(retry);
}

//  Rolls added by the interaction may be any of a few counts, or none, until the blinks since rule some out.
//  Each count still possible is tried alone, and the counts are narrowed to those that fit.
//  Once only one fits, it is used from then on.
static void settle_extra_rolls(
    SingleSwitchProgramEnvironment& env, PokemonSceneRequest& request, PokemonSceneResult& found
){
    for (size_t i = 0; i < request.model.extra_rolls.size(); i++){
        PokemonSceneExtraRolls& added = request.model.extra_rolls[i];
        if (added.settled() || request.ticks <= added.after_tick + 1){
            continue;
        }
        auto fit_alone = [&](uint32_t count){
            PokemonSceneRequest alone = request;
            alone.model.extra_rolls[i].settle(count);
            return reidentify_with_pokemon(alone);
        };

        uint32_t lowest = UINT32_MAX;
        uint32_t highest = 0;
        PokemonSceneResult lowest_found;
        for (uint32_t count = added.least; count <= added.most; count++){
            PokemonSceneResult result = fit_alone(count);
            if (!result.success){
                continue;
            }
            if (lowest == UINT32_MAX){
                lowest = count;
                lowest_found = std::move(result);
            }
            highest = count;
        }
        PokemonSceneResult none_found;
        bool none_fits = false;
        if (added.none_chance > 0){
            none_found = fit_alone(0);
            none_fits = none_found.success;
        }

        uint32_t first = added.least;
        if (lowest == UINT32_MAX){
            if (!none_fits){
                continue;
            }
            added.settle(0);
            found = std::move(none_found);
        }else if (lowest == highest && !none_fits){
            added.settle(lowest);
            found = std::move(lowest_found);
        }else{
            bool none_was_possible = added.none_chance > 0;
            if (lowest == added.least && highest == added.most && none_fits == none_was_possible){
                continue;
            }
            added.least = lowest;
            added.most = highest;
            if (!none_fits){
                added.none_chance = 0;
            }
            found = reidentify_with_pokemon(request);
        }

        std::string text = "Rolls added after tick " + std::to_string(added.after_tick) + ": the blinks since fit ";
        if (added.settled()){
            env.log(
                text + "only " + rolls_text(added) + ", which is used from now on.",
                added.least == first ? COLOR_BLUE : COLOR_ORANGE
            );
        }else{
            env.log(text + rolls_text(added) + ".");
        }
    }
}


bool follow_pokemon_scene(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    const BlinkRecoveryConfig& config,
    PokemonSceneRecovery& scene,
    WallClock until
){
    if (!scene.success || scene.thresholds.size() != watchers.size()){
        scene.failure_reason = "the scene has not been placed";
        return false;
    }

    std::vector<WallClock> newest_blink(watchers.size(), WallClock::min());
    if (scene.next_nudge == WallClock::min()){
        scene.next_nudge = current_time() + config.keep_awake_interval;
    }
    size_t guesses_shown = scene.guesses.size();

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    while (current_time() < until){
        subcontext.wait_until(std::min(until, current_time() + config.poll_interval));
        keep_awake_if_due(context, scene.next_nudge, config.keep_awake_interval);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watchers, matches, origin)){
            continue;
        }
        //  The blinks before and after a shift, such as the camera zooming in for the interaction.
        double shift_from = scene.shifted_after == WallClock::max()
            ? std::numeric_limits<double>::infinity()
            : std::chrono::duration<double>(scene.shifted_after - origin).count();

        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(matches, scene.thresholds, origin);
        drop_unwatched_blinks(streams, origin, scene.unwatched);
        if (!any_new_blinks(streams, origin, newest_blink)){
            continue;
        }

        std::vector<std::vector<BlinkEvent>> before(streams.size());
        bool any_after = false;
        for (size_t s = 0; s < streams.size(); s++){
            for (const BlinkEvent& event : streams[s]){
                if (event.seconds < shift_from){
                    before[s].emplace_back(event);
                }else{
                    any_after = true;
                }
            }
        }

        //  A small error in the tick length adds up over a long wait, so it is measured again from every blink.
        //  The blinks after a shift are left out, since they are off by a little.
        double tick_seconds = refine_tick_seconds(before, scene.model.tick_seconds);
        double zero_seconds = fit_tick_zero(before, tick_seconds);
        WallClock tick_zero = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(zero_seconds)
        );

        if (any_after){
            double shift = shift_blinks_after(streams, shift_from, zero_seconds, tick_seconds);
            if (std::abs(shift - scene.shift_seconds) >= 0.03){
                env.log(
                    "The blinks since the interaction are " + tostr_fixed(std::abs(shift), 3) + "s "
                    + (shift < 0 ? "early" : "late") + " on the ticks before, on average. They are moved by that.",
                    COLOR_BLUE
                );
            }
            scene.shift_seconds = shift;
        }

        PokemonSceneRequest request;
        request.base_state = scene.base_state;
        request.search_min = UINT64_MAX;
        request.search_max = 0;
        for (const PokemonSceneGuess& guess : scene.guesses){
            request.search_min = std::min(request.search_min, guess.first_advance);
            request.search_max = std::max(request.search_max, guess.first_advance);
        }
        request.model = scene.model;
        request.model.tick_seconds = tick_seconds;
        if (!scene_eyes(streams, scene.slots, origin, tick_zero, tick_seconds, request.eyes, request.ticks)){
            env.log("Two blinks were read on one tick. They are left for now.", COLOR_ORANGE);
            continue;
        }
        if (request.ticks <= scene.ticks){
            continue;
        }
        request.unwatched = unwatched_ticks(scene.unwatched, tick_zero, tick_seconds, request.ticks);

        PokemonSceneResult found = reidentify_with_pokemon(request);

        if (!found.success && !found.ambiguous){
            recount_interaction(env, scene, request, found);
        }

        if (!found.success){
            scene.failure_reason = "no guess about the Pokemon's timing fits the blinks up to tick "
                + std::to_string(request.ticks - 1) + " (" + found.failure_reason
                + "), so the state may have moved or a blink was misread";
            env.log("The scene was lost: " + scene.failure_reason + ".", COLOR_ORANGE);
            return false;
        }

        settle_extra_rolls(env, request, found);

        double old_tick_seconds = scene.model.tick_seconds;
        scene.model = request.model;
        scene.tick_zero = tick_zero;
        scene.ticks = request.ticks;
        scene.guesses = std::move(found.guesses);

        if (scene.guesses.size() != guesses_shown || std::abs(tick_seconds - old_tick_seconds) >= 0.0005){
            guesses_shown = scene.guesses.size();
            env.log(
                "Tick " + std::to_string(request.ticks - 1) + ": " + std::to_string(guesses_shown)
                + " guess(es) about the Pokemon's timing remain. Tick length "
                + tostr_fixed(tick_seconds, 4) + "s."
            );
        }
    }
    return true;
}


void save_pokemon_scene_record(
    SingleSwitchProgramEnvironment& env,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const PokemonSceneRecovery& scene,
    const std::string& outcome
){
    if (scene.record_folder.empty()){
        return;
    }

    RecoveryTrace trace;
    std::vector<std::vector<BlinkMatchSample>> matches;
    WallClock origin = WallClock::max();
    for (const std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        matches.emplace_back(watcher->samples());
        if (!matches.back().empty()){
            origin = std::min(origin, matches.back()[0].timestamp);
        }
    }
    if (origin != WallClock::max() && scene.thresholds.size() == watchers.size()){
        trace.streams = build_blink_streams(matches, scene.thresholds, origin);
        trace.origin = origin;
    }
    trace.thresholds = scene.thresholds;
    trace.period_seconds = scene.model.tick_seconds;

    auto epoch_ms = [](WallClock time){
        return std::to_string(
            std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count()
        );
    };
    std::vector<std::pair<std::string, std::string>> extra{
        {"pokemon", std::to_string(scene.model.pokemon)},
        {"search_min", std::to_string(scene.search_min)},
        {"search_max", std::to_string(scene.search_max)},
        {"guesses", std::to_string(scene.guesses.size())},
    };
    //  Rolls added by the interaction, and when the eye was not watched.
    std::string added;
    for (const PokemonSceneExtraRolls& rolls : scene.model.extra_rolls){
        //  A "+" marks a count the blinks had not settled, which may be more, up to the number after it.
        //  A "|0" marks that none at all was still possible.
        added += (added.empty() ? "" : ",") + std::to_string(rolls.after_tick) + ":" + std::to_string(rolls.least)
            + (rolls.most > rolls.least ? "+" + std::to_string(rolls.most - rolls.least) : "")
            + (rolls.none_chance > 0 ? "|0" : "");
    }
    if (!added.empty()){
        extra.emplace_back("extra_rolls", added);
    }
    std::string unwatched;
    for (const std::pair<WallClock, WallClock>& span : scene.unwatched){
        unwatched += (unwatched.empty() ? "" : ",") + epoch_ms(span.first) + "-" + epoch_ms(span.second);
    }
    if (!unwatched.empty()){
        extra.emplace_back("unwatched_epoch_ms", unwatched);
    }
    if (scene.success){
        extra.emplace_back("tick_zero_epoch_ms", epoch_ms(scene.tick_zero));
        extra.emplace_back("tick_seconds", tostr_fixed(scene.model.tick_seconds, 6));
        extra.emplace_back("ticks", std::to_string(scene.ticks));
        if (!scene.guesses.empty()){
            extra.emplace_back("first_advance", std::to_string(scene.guesses[0].first_advance));
        }
    }

    write_recovery_record(
        env, scene.record_folder, watchers, scene.model.humanoids, trace, outcome,
        scene.failure_reason, "base", scene.base_state, scene.slots, extra
    );
}

}
}
}
