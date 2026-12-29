/*  BDSP Dex Trips
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DexListDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuCursorDetector.h"
#include "PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP_RngTools.h"
#include "PokemonBDSP_DexTrips.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


static double seconds_since(WallClock start){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        current_time() - start
    ).count();
}


bool open_pokedex(VideoStream& stream, ProControllerContext& context){
    if (!open_menu_to(stream, context, MenuCursorPosition::POKEDEX)){
        stream.log_warning("Could not move the menu cursor to the Pokedex.");
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 500ms);
    context.wait_for_all_requests();
    DexListWatcher list(DexListCheck::Open);
    int ret = wait_until(stream, context, 10s, {list});
    if (ret < 0){
        stream.log_warning("The Pokedex list did not come up.");
        return false;
    }

    //  Once unlocked, the National Pokedex always comes up first.
    //  The Sinnoh one has fewer entries that were not seen, so switch to it.
    for (size_t tries = 0; tries < 3; tries++){
        VideoSnapshot frame = stream.video().snapshot();
        if (!frame || !DexListDetector::is_national(frame)){
            return true;
        }
        pbf_press_button(context, BUTTON_R, 160ms, 500ms);
        context.wait_for_all_requests();
        DexListWatcher sinnoh(DexListCheck::Sinnoh);
        if (wait_until(stream, context, 3s, {sinnoh}) >= 0){
            return true;
        }
    }
    stream.log_warning("Could not switch to the Sinnoh Pokedex. Using the National one.");
    return true;
}


//  Hold the direction until the list reaches that end.
static bool scroll_to(VideoStream& stream, ProControllerContext& context, DexListCheck end){
    DpadPosition direction = end == DexListCheck::AtTop ? DPAD_UP : DPAD_DOWN;
    context.wait_for_all_requests();
    DexListWatcher watcher(end);
    int ret = run_until<ProControllerContext>(
        stream, context,
        [direction](ProControllerContext& context){
            pbf_press_dpad(context, direction, 180s, 0ms);
        },
        {watcher}
    );
    pbf_wait(context, 300ms);
    context.wait_for_all_requests();
    if (ret < 0){
        stream.log_warning(std::string("The Pokedex list never reached the ")
            + (end == DexListCheck::AtTop ? "top" : "bottom") + ".");
        return false;
    }
    return true;
}

size_t scroll_pokedex(
    VideoStream& stream, ProControllerContext& context,
    size_t passes, bool& positioned
){
    positioned = false;
    context.wait_for_all_requests();
    VideoSnapshot frame = stream.video().snapshot();
    if (!frame || !DexListDetector::list_open(frame)){
        stream.log_warning("The Pokedex list is not showing.");
        return 0;
    }

    DexListCheck next = DexListCheck::AtBottom;
    if (DexListDetector::at_bottom(frame) && !DexListDetector::at_top(frame)){
        next = DexListCheck::AtTop;
    }else if (!DexListDetector::at_top(frame)){
        positioned = true;
        if (!scroll_to(stream, context, DexListCheck::AtTop)){
            return 0;
        }
    }

    size_t done = 0;
    while (done < passes){
        if (!scroll_to(stream, context, next)){
            break;
        }
        done++;
        next = next == DexListCheck::AtTop ? DexListCheck::AtBottom : DexListCheck::AtTop;
    }
    return done;
}


//  With the list open, make sure the cursor is on a seen entry with another next to it.
//  Stepping between two entries that were not seen adds no advances.
//  "on_first" says which of the two the cursor is on, and is updated.
//  The list may have opened at the top, so look down from the cursor.
//  "moves" is set to how many moves were made, even if there is no such pair.
//  Returns false if there is none.
static bool move_to_seen_pair(
    VideoStream& stream, ProControllerContext& context, bool& on_first, size_t& moves
){
    moves = 0;
    //  The National Dex has 493 entries.
    while (moves < 500){
        context.wait_for_all_requests();
        VideoSnapshot frame = stream.video().snapshot();
        if (!frame || !DexListDetector::list_open(frame)){
            stream.log_warning("The Pokedex list is not showing.");
            return false;
        }
        if (DexListDetector::entry_seen(frame, 0)){
            if (!on_first && DexListDetector::entry_seen(frame, -1)){
                return true;
            }
            if (DexListDetector::entry_seen(frame, 1)){
                on_first = true;
                return true;
            }
        }
        if (DexListDetector::at_bottom(frame)){
            break;
        }
        //  Go to the first pair showing, or as far as the last full row.
        int down = 3;
        for (int row = 1; row < 3; row++){
            if (DexListDetector::entry_seen(frame, row) && DexListDetector::entry_seen(frame, row + 1)){
                down = row;
                break;
            }
        }
        for (int c = 0; c < down; c++){
            pbf_press_dpad(context, DPAD_DOWN, 80ms, 250ms);
            moves++;
        }
        //  Let the list stop moving.
        pbf_wait(context, 300ms);
    }
    stream.log_warning("No two seen " + STRING_POKEMON + " next to each other were found in the " + STRING_POKEDEX + ".");
    return false;
}


void DexHistory::clear(){
    *this = DexHistory();
}

double DexHistory::per_step() const{
    return m_steps_measured ? m_per_step : 0;
}
double DexHistory::per_pass() const{
    double passes = 0;
    double advances = 0;
    for (const ScrollSample& sample : m_scrolls){
        passes += (double)sample.passes;
        advances += sample.advances;
    }
    return passes > 0 ? advances / passes : 0;
}
double DexHistory::pass_seconds() const{
    double passes = 0;
    double seconds = 0;
    for (const ScrollSample& sample : m_scrolls){
        passes += (double)sample.passes;
        seconds += sample.seconds;
    }
    return passes > 0 ? seconds / passes : 0;
}

DexPlan DexHistory::plan(uint64_t distance, double advances_per_second, double extra_seconds) const{
    DexPlan ret;
    //  About 300 advances covers what opening and closing the dex adds.
    if (!m_open_measured){
        if ((double)distance > advances_per_second * (300 + extra_seconds) + 300){
            ret = DexPlan{DexPlan::Kind::Steps, 0, true};
        }
        return ret;
    }

    //  Leave time for the state reidentification from blinks
    double reserve = advances_per_second * (m_trip_seconds + 60 + extra_seconds);
    double rest = (double)distance - reserve - (double)m_open;
    if (rest <= 0){
        return ret;
    }

    //  10 steps add about 160, plus the blinks during the 6 seconds they take.
    if (!m_steps_measured){
        if (rest > 240 + advances_per_second * 6){
            ret = DexPlan{DexPlan::Kind::Steps, 10, true};
        }
        return ret;
    }

    //  One scroll down and back up adds about 3500.
    if (m_scrolls.empty() && !m_too_few && rest > 4000){
        return DexPlan{DexPlan::Kind::Scroll, 2, true};
    }

    //  Each pass or step also lets the blinks run while it happens.
    double pass = per_pass() + advances_per_second * pass_seconds();
    if (!m_scrolls.empty() && !m_too_few && pass > 0){
        //  Scrolls vary by up to about 5%, so they cover 95% of the way and steps finish the rest.
        //  Scrolls slow down after a few hundred in a row, so at most 100.
        size_t passes = (size_t)(rest * 0.95 / pass);
        passes = std::min<size_t>(passes - passes % 2, 100);
        if (passes >= 2){
            ret.kind = DexPlan::Kind::Scroll;
            ret.count = passes;
            return ret;
        }
    }

    double step = per_step() + advances_per_second * m_step_seconds;
    if (per_step() > 0 && step > 0){
        //  Steps barely vary, so they leave only 2 steps' worth.
        double left = rest - 2 * step;
        if (left > step){
            ret.kind = DexPlan::Kind::Steps;
            ret.count = std::min<size_t>((size_t)(left / step), 300);
        }
    }
    return ret;
}

double DexHistory::expected_scroll(size_t passes) const{
    return (double)m_open + per_pass() * (double)passes;
}
double DexHistory::expected_steps(size_t steps) const{
    return (double)m_open + per_step() * (double)steps;
}

uint64_t DexHistory::scroll_search_margin(size_t passes) const{
    //  Before a scroll was measured, how far it goes is not known.
    if (m_scrolls.empty()){
        return 2000000;
    }
    return (uint64_t)(expected_scroll(passes) * 2) + 10000;
}
uint64_t DexHistory::step_search_margin(size_t steps) const{
    if (!m_steps_measured){
        return 100 * (uint64_t)steps + 10000;
    }
    return (uint64_t)(expected_steps(steps) * 2) + 2000;
}

uint64_t DexHistory::advances_within(double seconds, double advances_per_second) const{
    if (m_scrolls.empty() || seconds <= 0 || pass_seconds() <= 0){
        return 0;
    }
    double per_second = (per_pass() + advances_per_second * pass_seconds()) / pass_seconds();
    //  Whole trips advance at about 70% of the scrolling rate
    return (uint64_t)(per_second * 0.70 * seconds);
}

void DexHistory::record_open(Logger& logger, int64_t advances, double trip_seconds){
    m_open = std::max<int64_t>(advances, 0);
    m_trip_seconds = trip_seconds;
    m_open_measured = true;
    logger.info("Opening and closing the " + STRING_POKEDEX + " adds " + std::to_string(m_open) + " advances.", COLOR_BLUE);
}

void DexHistory::record_steps(Logger& logger, size_t steps, int64_t advances, double seconds){
    m_steps_measured = true;
    if (steps == 0){
        return;
    }
    m_per_step = (double)(advances - m_open) / (double)steps;
    m_step_seconds = seconds / (double)steps;
    //  Steps between entries that were not seen add nothing, but the count can be off by an advance or two.
    if (m_per_step < 2){
        logger.warning("Steps add almost nothing, so they are not used.");
        m_per_step = 0;
        return;
    }
    logger.info("Each step adds " + tostr_default(m_per_step) + " advances.", COLOR_BLUE);
}

void DexHistory::record_scroll(
    Logger& logger, size_t passes, size_t moves, int64_t advances, double seconds
){
    if (passes == 0){
        return;
    }
    double scrolled = (double)(advances - m_open) - per_step() * (double)moves;
    m_scrolls.emplace_back(ScrollSample{passes, scrolled, seconds});
    logger.info("Each scroll adds " + tostr_default(scrolled / (double)passes) + " advances.", COLOR_BLUE);
    //  Fewer than 50 advances per scroll is not worth the trip.
    if (scrolled / (double)passes < 50){
        logger.info("Too few to be worth scrolling. Only stepping from now on.", COLOR_ORANGE);
        m_too_few = true;
    }
}


//  Leave the blinks: close the dialogue box and stop showing the eye's box,
//  which is covered until the state is found again.
//  Returns when the blinks were left.
static bool leave_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    WallClock& left_at, std::string& failure_reason
){
    if (!close_overworld_dialog(env.console, context)){
        failure_reason = "the dialogue box would not close";
        return false;
    }
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        watcher->hide_tracking_box();
    }
    left_at = current_time();
    return true;
}

//  Come back to the blinks after leaving them at "left_at", and find the state again.
//  "search_margin" is how many advances past the blinks alone to look.
//  On success, "recovery" is the new state,
//  and the result says how many advances the trip added and where the new numbering starts.
//  If "close_margin" is not 0, the state is first looked for only that close
//  to where the blinks alone would put it.
//  If "keep_tick_times" is set, the trip was short enough that the old tick times can be trusted,
//  and they are kept.
static TripResult find_state_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config,
    WallClock left_at, uint64_t search_margin, uint64_t close_margin, bool keep_tick_times,
    BlinkRecovery& recovery
){
    TripResult ret;

    uint8_t humanoids = recovery.clock.humanoids;
    double advances_per_second = humanoids / recovery.clock.tick_seconds;

    if (!return_to_blinks(env, context, eye_box, watchers)){
        ret.failure_reason = "the dialogue box from Plus never came up after the trip";
        return ret;
    }

    //  Search from where the state was on leaving, so only this trip's advances are generated.
    uint64_t search_from = recovery.clock.advance_at(left_at);
    Xorshift128 left_rng(recovery.state);
    left_rng.advance(search_from);
    Xorshift128State left_state = left_rng.state();
    //  Look as far as the state can get before a search that starts now times out.
    auto search_max = [&](const BlinkRecoveryConfig& config) -> uint64_t{
        return recovery.clock.advance_at(current_time()) - search_from
            + (uint64_t)((double)config.reidentify_timeout.count() * advances_per_second)
            + search_margin;
    };

    BlinkRecoveryConfig place_config = blink_config;
    //  With more than one eye, each eye's slot in the tick.
    if (blink_config.slots.size() != watchers.size()){
        //  Only the player's eye, which rolls first in each tick.
        place_config.slots = {0};
    }
    place_config.find_other_slots = false;
    place_config.reidentify_min_eyes = 1;
    place_config.reidentify_blinks = 8;
    place_config.max_reidentify_blinks = 24;
    place_config.reidentify_timeout = std::chrono::seconds(600);
    display.reset();
    BlinkRecovery placed;
    if (close_margin > 0){
        BlinkRecoveryConfig close_config = place_config;
        //  A range this small needs fewer blinks.
        close_config.reidentify_blinks = 4;
        close_config.reidentify_timeout = 90s;
        const AdvanceClock clock = recovery.clock;
        //  Where the blinks alone put the chain's first blink, counted from "left_state".
        auto narrow = [&](WallClock first_blink, uint64_t& low, uint64_t& high){
            uint64_t at = clock.advance_at(first_blink);
            uint64_t expected = at > search_from ? at - search_from : 0;
            //  From 20 advances before, for the clock's error.
            low = std::max(low, expected > 20 ? expected - 20 : 0);
            high = std::min(high, expected + close_margin);
        };
        placed = reidentify_state_from_blinks(
            env, context, watchers, callbacks, display, close_config,
            left_state, 0, search_max(close_config), narrow
        );
        if (!placed.success){
            env.log_warning("State not found near where expected. Searching the full range.");
            display.reset();
        }
    }
    if (!placed.success){
        placed = reidentify_state_from_blinks(
            env, context, watchers, callbacks, display, place_config,
            left_state, 0, search_max(place_config)
        );
    }
    if (!placed.success){
        ret.failure_reason = "could not find the state again: " + placed.failure_reason;
        return ret;
    }

    //  Compare with where the blinks alone would have taken it.
    auto measure = [&](const BlinkRecovery& found) -> bool{
        uint64_t placed_shift = 0;
        if (!advances_between(left_state, found.state, humanoids, placed_shift)){
            ret.failure_reason = "the state found is not the one from before the trip";
            return false;
        }
        ret.new_base = search_from + placed_shift;
        WallClock now = current_time();
        ret.added = (int64_t)(ret.new_base + found.clock.advance_at(now))
            - (int64_t)recovery.clock.advance_at(now);
        return true;
    };
    if (!measure(placed)){
        return ret;
    }

    //  Place the state again from more blinks, over the full range.
    bool placed_again = false;
    auto place_again = [&](const std::string& why) -> bool{
        env.log_warning(why + " Placing the state again from more blinks.");
        uint64_t first_base = ret.new_base;
        display.reset();
        BlinkRecovery again = reidentify_state_from_blinks(
            env, context, watchers, callbacks, display, place_config,
            left_state, 0, search_max(place_config)
        );
        if (!again.success || !measure(again)){
            ret.failure_reason = "could not place the state again"
                + (again.success ? "" : ": " + again.failure_reason);
            return false;
        }
        placed = again;
        placed_again = true;
        if (ret.new_base != first_base){
            env.log_warning("Placed again " + std::to_string((int64_t)ret.new_base - (int64_t)first_base)
                + " advance(s) from the first placement.");
        }
        return true;
    };

    //  After reopening the registered item menu, the clocks give a rough count of the advances added.
    //  If the count from the blinks and the count from the clocks disagree by at least 2,
    //  place the state again from more blinks.
    if (close_margin > 0 && humanoids > 1){
        int64_t h = humanoids;
        int64_t difference = (((int64_t)(ret.new_base % humanoids) - ret.added) % h + h) % h;
        if (difference > h / 2){
            difference -= h;
        }
        if (std::abs(difference) >= 2 && !place_again(
            "The blinks put the shift at " + std::to_string(ret.new_base % humanoids)
                + " but the clocks at about " + std::to_string(ret.added)
        )){
            return ret;
        }
    }

    if (keep_tick_times){
        double tick = recovery.clock.tick_seconds;
        auto tick_move = [&]{
            double since = recovery.clock.seconds_since_tick(placed.clock.anchor_time);
            return since > tick / 2 ? tick - since : -since;
        };
        double move = tick_move();
        //  Further off than 0.1s, the few blinks may have been placed a tick off.
        //  Place the state again from more blinks first.
        if (std::abs(move) > 0.1 && !placed_again){
            if (!place_again("The new blinks put the ticks " + tostr_fixed(-move, 3) + "s off.")){
                return ret;
            }
            move = tick_move();
        }
        //  Still further off than 0.1s, something went wrong, and the new times are used.
        if (std::abs(move) <= 0.1){
            placed.clock.anchor_time += std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(move)
            );
        }else{
            env.log_warning("The new blinks put the ticks " + tostr_fixed(-move, 3) + "s off. Using the new times.");
        }
    }

    recovery = placed;
    ret.success = true;
    return ret;
}


bool dex_scroll_presses(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    size_t passes, size_t pair_entry,
    DexTripPresses& presses
){
    if (!leave_blinks(env, context, watchers, presses.left_at, presses.failure_reason)){
        return false;
    }
    if (!open_pokedex(env.console, context)){
        presses.failure_reason = "could not open the " + STRING_POKEDEX;
        return false;
    }
    WallClock scroll_start = current_time();
    bool positioned = false;
    size_t done = scroll_pokedex(env.console, context, passes, positioned);
    //  End at the top, so the step pair can be found from there.
    if (done > 0){
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && !DexListDetector::at_top(frame)){
            if (scroll_to(env.console, context, DexListCheck::AtTop)){
                done++;
            }
        }
    }
    double scroll_seconds = seconds_since(scroll_start);
    //  From the top, down to the upper entry of the step pair.
    size_t moves = 0;
    for (size_t c = 1; c < pair_entry; c++){
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 500ms);
        moves++;
    }
    //  Back to the menu, then out of it.
    pbf_press_button(context, BUTTON_B, 160ms, 2000ms);
    pbf_press_button(context, BUTTON_B, 160ms, 1500ms);
    context.wait_for_all_requests();
    presses.passes = done;
    presses.moves = moves;
    presses.seconds = scroll_seconds;
    if (done == 0){
        presses.failure_reason = "could not scroll the " + STRING_POKEDEX;
        return false;
    }
    if (positioned){
        env.log_info("The " + STRING_POKEDEX + " list was moved to the top before scrolling.");
    }
    return true;
}


TripResult dex_scroll_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config,
    size_t passes, size_t pair_entry, uint64_t search_margin,
    BlinkRecovery& recovery
){
    TripResult ret;
    DexTripPresses presses;
    if (!dex_scroll_presses(env, context, watchers, passes, pair_entry, presses)){
        ret.failure_reason = presses.failure_reason;
        return ret;
    }

    ret = find_state_again(
        env, context, eye_box, watchers, callbacks, display, blink_config,
        presses.left_at, search_margin, 0, false, recovery
    );
    ret.passes = presses.passes;
    ret.moves = presses.moves;
    ret.seconds = presses.seconds;
    if (!ret.success){
        return ret;
    }
    env.log_info("The scrolls added " + std::to_string(ret.added) + " advances. New state: "
        + recovery.state.to_string() + ".", COLOR_BLUE);
    return ret;
}


bool dex_step_presses(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    size_t steps, std::chrono::milliseconds step_wait, bool& on_first,
    DexTripPresses& presses
){
    if (!leave_blinks(env, context, watchers, presses.left_at, presses.failure_reason)){
        return false;
    }
    if (!open_pokedex(env.console, context)){
        presses.failure_reason = "could not open the " + STRING_POKEDEX;
        return false;
    }
    //  Let the first entry finish loading before stepping.
    pbf_wait(context, 1000ms);
    if (move_to_seen_pair(env.console, context, on_first, presses.moves) && presses.moves > 0){
        env.log_info("Moved down " + std::to_string(presses.moves) + " entries, to two that were seen.");
        pbf_wait(context, 1000ms);
    }
    context.wait_for_all_requests();
    //  Down from the upper entry, up from the lower one.
    WallClock step_start = current_time();
    for (size_t c = 0; c < steps; c++){
        pbf_press_dpad(context, on_first ? DPAD_DOWN : DPAD_UP, 80ms, step_wait);
        on_first = !on_first;
    }
    context.wait_for_all_requests();
    presses.seconds = seconds_since(step_start);
    //  Back to the menu, then out of it.
    pbf_press_button(context, BUTTON_B, 160ms, 2000ms);
    pbf_press_button(context, BUTTON_B, 160ms, 1500ms);
    context.wait_for_all_requests();
    return true;
}


TripResult dex_step_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config,
    size_t steps, std::chrono::milliseconds step_wait, bool& on_first, uint64_t search_margin,
    BlinkRecovery& recovery
){
    TripResult ret;
    DexTripPresses presses;
    if (!dex_step_presses(env, context, watchers, steps, step_wait, on_first, presses)){
        ret.failure_reason = presses.failure_reason;
        return ret;
    }

    ret = find_state_again(
        env, context, eye_box, watchers, callbacks, display, blink_config,
        presses.left_at, search_margin, 0, false, recovery
    );
    ret.moves = presses.moves;
    ret.seconds = presses.seconds;
    if (!ret.success){
        return ret;
    }
    env.log_info("The steps added " + std::to_string(ret.added) + " advances. New state: "
        + recovery.state.to_string() + ".", COLOR_BLUE);
    return ret;
}


TripResult reopen_blinks_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config, size_t reopens,
    BlinkRecovery& recovery
){
    TripResult ret;
    //  Close the box with its last B press and open the menu again immediately
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        watcher->hide_tracking_box();
    }
    context.wait_for_all_requests();
    WallClock left_at = current_time();
    //  The last B press on the box, then straight on to Plus.
    pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    //  The last reopen is done while finding the state again.
    for (size_t c = 1; c < reopens; c++){
        if (!open_player_blinks(env, context, eye_box)){
            ret.failure_reason = "the dialogue box from Plus never came up";
            return ret;
        }
        pbf_wait(context, 1000ms);
        pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    }

    ret = find_state_again(
        env, context, eye_box, watchers, callbacks, display, blink_config,
        //  Search 1000 past the expected advances.
        left_at, 1000, 30 + 2 * (uint64_t)reopens, true, recovery
    );
    if (!ret.success){
        return ret;
    }
    env.log_info("Reopening the menu added " + std::to_string(ret.added) + " advances. New state: "
        + recovery.state.to_string() + ".", COLOR_BLUE);
    return ret;
}



}
}
}
