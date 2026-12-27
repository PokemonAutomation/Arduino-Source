/*  BDSP Starter Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <compare>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <vector>
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP/Inference/Battles/PokemonBDSP_EndBattleDetector.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP_StarterNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


std::vector<BdspEyeTemplate> bedroom_eyes(){
    return {
        BdspEyeTemplate{
            "Player",
            {0.4784, 0.4616, 0.0063, 0.0259},
            {0.4708, 0.4500, 0.0214, 0.0491},
        },
    };
}

//  Barry's roll comes first in each tick, then the player's.
std::vector<BdspEyeTemplate> lake_eyes(){
    return {
        BdspEyeTemplate{
            "Player",
            {0.5081, 0.4569, 0.0130, 0.0231},
            {0.5026, 0.4472, 0.0240, 0.0426},
            1,
        },
        BdspEyeTemplate{
            "Rival",
            {0.5563, 0.4602, 0.0130, 0.0231},
            {0.5521, 0.4528, 0.0214, 0.0380},
            0,
        },
    };
}


static uint8_t starter_cursor_steps(BdspStarter starter){
    switch (starter){
    case BdspStarter::Turtwig:  return 0;
    case BdspStarter::Chimchar: return 1;
    case BdspStarter::Piplup:   return 2;
    }
    return 0;
}

//  behind the house to the north
void navigate_bedroom_to_skip_spot(Logger& logger, ProControllerContext& context){
    logger.info("Leaving the bedroom for the spot where advances pass quickly.");
    pbf_mash_button(context, BUTTON_B, 1000ms); //  exit dialogue with the Switch
    pbf_wait(context, 1000ms);
    pbf_press_dpad(context, DPAD_RIGHT, 1200ms, 1500ms);
    pbf_press_dpad(context, DPAD_DOWN, 2300ms, 500ms);
    pbf_press_dpad(context, DPAD_LEFT, 1100ms, 1000ms);
    pbf_press_dpad(context, DPAD_DOWN, 750ms, 4000ms);
    pbf_press_dpad(context, DPAD_LEFT, 850ms, 1000ms);
    pbf_press_dpad(context, DPAD_UP, 4100ms, 1000ms);
    pbf_press_dpad(context, DPAD_RIGHT, 950ms, 500ms);
    context.wait_for_all_requests();
}


void navigate_skip_spot_to_lakefront(Logger& logger, ProControllerContext& context){
    logger.info("Walking from the skip spot to the lakefront.");
    pbf_press_dpad(context, DPAD_LEFT, 1350ms, 500ms);
    pbf_press_dpad(context, DPAD_UP, 5000ms, 0ms);

    //  Clearing the dialogue with Barry
    pbf_mash_button(context, BUTTON_B, 5000ms);
    pbf_wait(context, 1000ms);

    pbf_press_dpad(context, DPAD_UP, 600ms, 1000ms);
    pbf_press_dpad(context, DPAD_LEFT, 8500ms, 1000ms);
    pbf_press_dpad(context, DPAD_UP, 1950ms, 1000ms);
    context.wait_for_all_requests();
}


void navigate_to_lake_blinks(Logger& logger, ProControllerContext& context){
    logger.info("Walking into the lake, then advancing to the lake blink position.");
    pbf_move_left_joystick(context, {0.0, 1.0}, 1600ms, 0ms);

    pbf_wait(context, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 4000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 2000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 2500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 5500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 4500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);
    context.wait_for_all_requests();
}

//  Press A through Barry's lines until both characters walk over to the tall grass
static bool advance_to_grass_walk(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context
){
    for (size_t c = 0; c < 10; c++){
        pbf_press_button(context, BUTTON_A, 100ms, 600ms);
        context.wait_for_all_requests();

        ShortDialogWatcher dialog;
        if (wait_until(env.console, context, 1500ms, {{dialog}}) < 0){
            env.log_debug("Walk into the grass seen after " + std::to_string(c + 1) + " press(es).");
            return true;
        }
    }
    return false;
}

void navigate_to_pre_briefcase(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log_info("Advancing to the pre-briefcase position.");

    //  Dismiss the first dialogue box after walking to the grass, then wait for the next one
    pbf_wait(context, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1000ms);
    context.wait_for_all_requests();
    {
        ShortDialogWatcher dialog;
        wait_until(env.console, context, 5000ms, {{dialog}});
        pbf_wait(context, 500ms);
        context.wait_for_all_requests();
    }

    if (advance_to_grass_walk(env, context)){
        //  Wait for the first box after the walk.
        ShortDialogWatcher dialog;
        wait_until(env.console, context, 8000ms, {{dialog}});
        pbf_wait(context, 500ms);
    }else{
        env.log_warning("Did not see the walk into the grass. Waiting a fixed time instead.");
        pbf_wait(context, 4000ms);
    }
    pbf_press_button(context, BUTTON_A, 100ms, 1800ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);
    context.wait_for_all_requests();
}


//  The briefcase press, the 4 s wait past its dialogue, and the press after it.
static Milliseconds briefcase_press_to_starly_ready(){
    return 80ms + 4000ms + 100ms;
}

//  The selecting press, the 1 s prompt animation, and moving the cursor onto "Yes".
static Milliseconds select_press_to_confirm_ready(){
    return 80ms + 1000ms + 100ms + 200ms;
}

static Milliseconds starly_press_to_select_ready(BdspStarter starter){
    return 80ms + 5500ms + 100ms + 1200ms
        + starter_cursor_steps(starter) * (100ms + 600ms);
}


//  The whole blind button press sequence
bool issue_starter_sequence(
    ProControllerContext& context,
    BdspStarter starter,
    double starly_seconds,
    double select_seconds,
    double confirm_seconds,
    std::string& failure_reason
){
    auto to_ms = [](double seconds){
        return std::chrono::duration_cast<Milliseconds>(
            std::chrono::duration<double>(seconds)
        );
    };

    //  Where the run stands after each fixed stretch,
    //  measured from the moment the briefcase press is completed
    Milliseconds starly_at = to_ms(starly_seconds);
    Milliseconds select_at = to_ms(select_seconds);
    Milliseconds confirm_at = to_ms(confirm_seconds);
    Milliseconds after_dialog = briefcase_press_to_starly_ready();
    Milliseconds after_starly = starly_at + starly_press_to_select_ready(starter);
    Milliseconds after_select = select_at + select_press_to_confirm_ready();

    auto too_tight = [&](const char* what, Milliseconds needed, Milliseconds have){
        failure_reason = std::string(what) + " is scheduled "
            + std::to_string((needed - have).count())
            + " ms before the navigation ahead of it can finish";
        return false;
    };
    if (starly_at < after_dialog){
        return too_tight("the Starly press", after_dialog, starly_at);
    }
    if (select_at < after_starly){
        return too_tight("the selecting press", after_starly, select_at);
    }
    if (confirm_at < after_select){
        return too_tight("the confirming press", after_select, confirm_at);
    }

    //  The briefcase press
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);

    //  Past the briefcase dialogue
    pbf_wait(context, 4000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);

    //  The Starly press
    pbf_wait(context, starly_at - after_dialog);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);

    //  Open the briefcase and hover over the chosen ball
    pbf_wait(context, 5500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);
    pbf_wait(context, 1200ms);
    for (uint8_t c = 0; c < starter_cursor_steps(starter); c++){
        pbf_press_dpad(context, DPAD_RIGHT, 100ms, 600ms);
    }

    //  The selecting press, then the cursor onto "Yes"
    pbf_wait(context, select_at - after_starly);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    pbf_wait(context, 1000ms);
    pbf_press_dpad(context, DPAD_UP, 100ms, 200ms);

    //  The confirming press
    pbf_wait(context, confirm_at - after_select);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);

    //  battle start
    pbf_wait(context, 3000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);

    context.wait_for_all_requests();
    return true;
}


//  Where the blind run leaves off.
//  Feedback-driven, since nothing past the confirming press is timed against the RNG.
bool clear_starter_battle(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log_info("Mashing A through the battle.");
    EndBattleWatcher battle_over;
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_A, 180s);
        },
        {{battle_over}}
    );
    if (ret < 0){
        env.log_warning("The battle never ended.");
        return false;
    }
    env.log_info("Battle over. Mashing B through the talk after it, trying the menu as we go.");

    MenuWatcher menu(COLOR_RED, true);
    ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            for (size_t c = 0; c < 40; c++){
                pbf_press_button(context, BUTTON_B, 100ms, 700ms);
                pbf_press_button(context, BUTTON_B, 100ms, 700ms);
                pbf_press_button(context, BUTTON_X, 100ms, 1200ms);
            }
        },
        {{menu}}
    );
    if (ret < 0){
        env.log_warning("Never got back to the overworld menu.");
        return false;
    }
    //  Close the menu, back to the overworld.
    pbf_press_button(context, BUTTON_B, 160ms, 1000ms);
    context.wait_for_all_requests();
    return true;
}


double seconds_to_move_to_starter(BdspStarter starter){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        starly_press_to_select_ready(starter) - 80ms
    ).count();
}

//  kept short to avoid extra blinks from the starter
double seconds_from_select_to_confirm(){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        select_press_to_confirm_ready() + 100ms
    ).count();
}


//  About how long navigate_to_pre_briefcase() takes.
//  It waits on dialogue boxes, so this is typical rather than exact.
double seconds_to_pre_briefcase(){
    return 21;
}


double seconds_from_briefcase_to_starly_ready(){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        briefcase_press_to_starly_ready()
    ).count();
}


namespace{

//  A Starly's next blink.
struct StarlyBlink{
    double time_seconds;
    uint8_t index;

    //  Member order is the tie-break
    auto operator<=>(const StarlyBlink&) const = default;
};

using BlinkQueue = std::priority_queue<
    StarlyBlink, std::vector<StarlyBlink>, std::greater<StarlyBlink>
>;

}


static void spend_advances(
    std::vector<double>& times, Xorshift128& rng,
    double now_seconds, uint64_t count
){
    for (uint64_t c = 0; c < count; c++){
        rng.next();
        times.emplace_back(now_seconds);
    }
}


//  The time of each advance after the briefcase is opened, up to "max_advances".
static std::vector<double> simulate_timeline(
    Xorshift128 rng,
    const StarterTimeline& timeline,
    uint64_t max_advances
){
    std::vector<double> times;
    double now = 0.0;

    //  Opening the briefcase, then the first burst.
    spend_advances(times, rng, now, 1 + (uint64_t)timeline.first_burst);

    BlinkQueue queue;
    for (uint8_t c = 0; c < timeline.starly; c++){
        double interval = bdsp_pokemon_blink_interval(rng.next());
        times.emplace_back(now);
        queue.push(StarlyBlink{now + interval, c});
    }

    uint64_t blinks = 0;
    bool second_burst_spent = false;

    while (times.size() < max_advances && !queue.empty()){
        StarlyBlink blink = queue.top();
        queue.pop();
        now = blink.time_seconds;

        if (!second_burst_spent && blinks >= timeline.second_burst_after_blinks){
            spend_advances(times, rng, now, timeline.second_burst);
            second_burst_spent = true;
        }

        blink.time_seconds += bdsp_pokemon_blink_interval(rng.next());
        times.emplace_back(now);

        queue.push(blink);
        blinks++;
    }
    return times;
}


//  The first Starly blink after the second burst.
static size_t first_free_blink(const StarterTimeline& timeline){
    size_t before_blinks = 1 + timeline.first_burst + timeline.starly;
    size_t last_waited = before_blinks + timeline.second_burst_after_blinks - 1;
    return last_waited + 1 + timeline.second_burst;
}


static size_t timeline_depth(const StarterTimeline& timeline, size_t max_schedules){
    return first_free_blink(timeline) + 4 * max_schedules + 2;
}

//  How many advances the scene can spend between the press and the starter.
static void schedule_span_bounds(
    const StarterTimeline& timeline, size_t max_schedules,
    uint64_t& lowest, uint64_t& highest
){
    lowest = first_free_blink(timeline) + 1 + timeline.advances_after_accept;
    highest = timeline_depth(timeline, max_schedules) - 1 + timeline.advances_after_accept;
}


//  Each way to time the presses after the briefcase press at "press".
static std::vector<PressSchedule> schedule_presses(
    const Xorshift128State& state,
    const StarterTimeline& timeline,
    const NavigationTimings& timings,
    uint64_t press,
    size_t max_schedules
){
    std::vector<PressSchedule> schedules;

    size_t first_free = first_free_blink(timeline);
    size_t last_waited = first_free - 1 - timeline.second_burst;

    Xorshift128 rng(state);
    rng.advance(press);
    std::vector<double> at = simulate_timeline(rng, timeline, timeline_depth(timeline, max_schedules));
    if (at.size() < first_free + 2){
        return schedules;
    }

    //  The second press goes between the last blink it waits for and the next.
    double starly = (at[last_waited] + at[last_waited + 1]) / 2;
    if (starly < timings.ready_seconds){
        return schedules;
    }
    double earliest_select = starly + timings.move_seconds;

    for (size_t blink = first_free;
        blink + 1 < at.size() && schedules.size() < max_schedules;
        blink++
    ){
        double gap_start = at[blink];
        double gap_end = at[blink + 1];

        //  Centred in the gap when there is room,
        //  pushed as late as the navigation demands when there is not.
        double select_at = std::max(
            (gap_start + gap_end - timings.prompt_seconds) / 2, earliest_select
        );
        double confirm_at = select_at + timings.prompt_seconds;
        if (select_at - gap_start < timings.guard_seconds
            || gap_end - confirm_at < timings.guard_seconds
        ){
            continue;
        }

        schedules.push_back(PressSchedule{
            /*span*/                  blink + 1 + timeline.advances_after_accept,
            /*starly_seconds*/        starly,
            /*select_seconds*/        select_at,
            /*confirm_seconds*/       confirm_at,
        });
    }

    return schedules;
}


TargetSelectionResult select_target(const TargetSearchRequest& request){
    TargetSelectionResult result;

    if (!request.wanted){
        result.failure_reason = "No filter was supplied, so nothing can be searched for.";
        return result;
    }

    BdspStaticSearcher searcher(request.state, request.pokemon, 0);

    //  How many advances the scene can spend between the press and the generation
    uint64_t lowest_span = 0;
    uint64_t highest_span = 0;
    schedule_span_bounds(request.timeline, request.max_schedules, lowest_span, highest_span);

    int64_t last_press = (int64_t)(request.first_press + request.window_advances);

    //  One sweep, walking the RNG forward rather than jumping to each advance.
    uint64_t scan_from = (uint64_t)std::max<int64_t>(
        0, (int64_t)request.first_press + (int64_t)lowest_span
    );
    uint64_t scan_to = (uint64_t)std::max<int64_t>(
        0, last_press + (int64_t)highest_span
    );
    std::map<uint64_t, BdspPokemonResult> wanted_targets;
    for (const BdspRngHit& hit : searcher.scan(scan_from, scan_to, request.wanted)){
        wanted_targets.emplace(hit.advances, hit.result);
    }

    if (wanted_targets.empty()){
        result.failure_reason = "no matches found within " + std::to_string(scan_to - scan_from + 1) + " advances";
        return result;
    }

    uint8_t press_step = request.humanoids == 0 ? 1 : request.humanoids;
    std::set<uint64_t> candidate_presses;
    for (const auto& item : wanted_targets){
        int64_t lowest_press = std::max(
            (int64_t)item.first - (int64_t)highest_span,
            (int64_t)request.first_press
        );
        int64_t highest_press = std::min(
            (int64_t)item.first - (int64_t)lowest_span,
            last_press
        );
        for (int64_t press = lowest_press; press <= highest_press; press++){
            if (press % press_step != 0){
                continue;
            }
            candidate_presses.insert((uint64_t)press);
        }
    }

    double seconds_per_advance = request.tick_seconds / (double)press_step;
    bool found = false;
    double best_seconds = 0;
    for (uint64_t press : candidate_presses){
        double press_at_seconds = (double)(press - request.first_press) * seconds_per_advance;
        if (found && press_at_seconds >= best_seconds){
            break;
        }
        for (const PressSchedule& option : schedule_presses(
            request.state, request.timeline, request.timings, press, request.max_schedules
        )){
            auto hit = wanted_targets.find(press + option.span);
            if (hit == wanted_targets.end()){
                continue;
            }
            if (!found || press_at_seconds + option.confirm_seconds < best_seconds){
                found = true;
                best_seconds = press_at_seconds + option.confirm_seconds;
                result.press_advance = press;
                result.schedule = option;
                result.target = hit->second;
            }
            //  the first hit is the best this press has to offer
            break;
        }
    }
    if (!found){
        //  Around one advance in fifty is unreachable due to rapid blinks
        result.failure_reason = std::to_string(wanted_targets.size())
            + " matching advance(s) in range, but none reachable";
        return result;
    }

    result.target_advance = result.press_advance + result.schedule.span;
    result.success = true;
    return result;
}


}
}
}
