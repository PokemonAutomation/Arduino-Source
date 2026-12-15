/*  BDSP RNG Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/DateManip/NintendoSwitch_DateManip.h"
#include "NintendoSwitch/Programs/DateSpam/NintendoSwitch_HomeToDateTime.h"
#include "Pokemon/Pokemon_Notification.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DexListDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuCursorDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/Battles/PokemonBDSP_EndBattleDetector.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP/Inference/ShinyDetection/PokemonBDSP_ShinyEncounterDetector.h"
#include "PokemonBDSP/Programs/PokemonBDSP_BasicCatcher.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP_RngTools.h"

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



BlinkSceneConfig dialog_blink_scene(size_t press_retries, Button retry_button){
    std::shared_ptr<ShortDialogDetector> dialog = std::make_shared<ShortDialogDetector>();
    BlinkSceneConfig scene;
    scene.frame_filter = [dialog](const ImageViewRGB32& frame){ return dialog->detect(frame); };
    scene.press_retries = press_retries;
    scene.retry_button = retry_button;
    return scene;
}


bool watch_eyes(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
){
    if (!locate_scene_eyes(env, context, setups, failure_reason)){
        return false;
    }
    EyeCaptureResult captured = record_eye_templates(
        env.logger(), env.console.video(), static_cast<CancellableScope&>(context), setups
    );
    if (!captured.success){
        failure_reason = captured.failure_reason;
        return false;
    }
    make_blink_watchers(env.console.overlay(), setups, captured.eyes, watchers, callbacks);
    return true;
}


bool start_blink_watchers(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate> setups,
    const BlinkSceneConfig& scene, const std::string& scene_name,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
){
    if (!wait_for_blink_scene(env, context, setups, scene, scene_name)){
        failure_reason = "never reached the " + scene_name + " position";
        return false;
    }
    return watch_eyes(env, context, setups, watchers, callbacks, failure_reason);
}


//  How many times the eyes are found and watched before giving up on a blink threshold.
const size_t FIND_EYES_TRIES = 3;

BlinkRecovery recover_state_or_find_eyes_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    BlinkRecoveryConfig config
){
    for (size_t attempt = 1;; attempt++){
        //  The last try gets the full time.
        config.give_up_if_noisy = attempt < FIND_EYES_TRIES;
        BlinkRecovery recovery = recover_state_from_blinks(
            env, context, watchers, callbacks, display, config
        );
        if (recovery.success || !recovery.no_threshold || attempt >= FIND_EYES_TRIES){
            return recovery;
        }
        env.log("Could not read the blinks: " + recovery.failure_reason
            + ". Finding the eyes again (try " + std::to_string(attempt + 1) + " of "
            + std::to_string(FIND_EYES_TRIES) + ").", COLOR_ORANGE);

        //  The callbacks point to the watchers.
        callbacks.clear();
        watchers.clear();
        std::vector<BdspEyeTemplate> found = setups;
        std::string failure;
        if (!watch_eyes(env, context, found, watchers, callbacks, failure)){
            recovery.failure_reason += "; then " + failure;
            return recovery;
        }
    }
}


std::vector<BdspEyeTemplate> player_eye(const ImageFloatBox& eye_box){
    return {BdspEyeTemplate{"Player", eye_box, eye_box, 0}};
}

void open_registered_items(ProControllerContext& context){
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
}

bool open_player_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box
){
    BlinkSceneConfig scene = dialog_blink_scene(5);
    //  B first, in case the menu came up without its dialogue box.
    scene.retry_press = [](ProControllerContext& context){
        pbf_mash_button(context, BUTTON_B, 1s);
        open_registered_items(context);
    };
    ShortDialogDetector dialog;
    for (size_t attempt = 0; attempt < 2; attempt++){
        open_registered_items(context);
        if (!wait_for_blink_scene(env, context, player_eye(eye_box), scene, "Overworld blinks")){
            return false;
        }
        //  The box takes two B presses to close. The first press is made now for a quicker close later
        pbf_press_button(context, BUTTON_B, 80ms, 600ms);
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && dialog.detect(frame)){
            return true;
        }
        env.log("The dialogue box closed on the first B press. Opening it again.", COLOR_ORANGE);
    }
    return false;
}


bool start_eye_watcher(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    const std::function<ImageFloatBox()>& draw_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason,
    const std::vector<BdspEyeTemplate>& other_eyes
){
    //  Open the box, unless one is already up.
    ShortDialogDetector dialog;
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame || !dialog.detect(frame)){
        if (!open_player_blinks(env, context, eye_box)){
            failure_reason = "the dialogue box from Plus never came up with the player holding still";
            return false;
        }
    }
    std::vector<BdspEyeTemplate> setups = player_eye(draw_box ? draw_box() : eye_box);
    setups.insert(setups.end(), other_eyes.begin(), other_eyes.end());
    return watch_eyes(env, context, setups, watchers, callbacks, failure_reason);
}


bool return_to_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers
){
    if (!open_player_blinks(env, context, eye_box)){
        return false;
    }
    WallClock now = current_time();
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        watcher->discard_before(now);
    }
    return true;
}


bool close_overworld_dialog(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ShortDialogDetector dialog;
    for (size_t attempt = 0; attempt < 5; attempt++){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && !dialog.detect(frame)){
            return true;
        }
        pbf_press_button(context, BUTTON_B, 100ms, 700ms);
    }
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    return frame && !dialog.detect(frame);
}

bool open_start_menu(SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t tries){
    for (size_t c = 0; c < tries; c++){
        pbf_press_button(context, BUTTON_X, 160ms, 0ms);
        context.wait_for_all_requests();
        MenuWatcher menu;
        if (wait_until(env.console, context, 3s, {{menu}}) == 0){
            context.wait_for(100ms);
            return true;
        }
        env.log("The menu did not open (try " + std::to_string(c + 1) + " of "
            + std::to_string(tries) + ").", COLOR_ORANGE);
        //  Close whatever is in the way, or the menu if it opened without being seen.
        pbf_mash_button(context, BUTTON_B, 1s);
    }
    return false;
}

bool open_menu_from_blinks(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    pbf_press_button(context, BUTTON_X, 160ms, 0ms);
    context.wait_for_all_requests();
    MenuWatcher menu;
    if (wait_until(env.console, context, 3s, {{menu}}) == 0){
        context.wait_for(100ms);
        return true;
    }
    //  The menu did not come up. Close whatever is open and try again
    env.log("The menu did not open right after closing the dialogue box. Trying again.", COLOR_ORANGE);
    pbf_mash_button(context, BUTTON_B, 1s);
    if (!close_overworld_dialog(env, context)){
        return false;
    }
    overworld_to_menu(env.console, context);
    return true;
}



void set_clock_hour_from_home(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t hour
){
    DateReader reader(env.console);
    VideoOverlaySet overlays(env.console.overlay());
    reader.make_overlays(overlays);

    home_to_date_time(env.console, context, true);
    pbf_press_button(context, BUTTON_A, 160ms, 400ms);
    context.wait_for_all_requests();

    DateChangeWatcher window(env.console);
    if (wait_until(env.console, context, 10s, {window}) < 0){
        throw UserSetupError(env.logger(),
            "Could not open the Switch's date and time setting. Turn off \"Synchronize Clock "
            "via Internet\" in the system settings."
        );
    }
    context.wait_for(250ms);

    DateTime time = reader.read_date(env.logger(), env.console.video().snapshot()).second;
    time.hour = (int8_t)hour;
    time.minute = 0;
    reader.set_date(env.program_info(), env.console, context, time);

    //  Commit, then back to the Home menu.
    pbf_press_button(context, BUTTON_A, 160ms, 240ms);
    pbf_press_button(context, BUTTON_HOME, 160ms, ConsoleSettings::instance().SETTINGS_TO_HOME_DELAY0);
    context.wait_for_all_requests();
    env.log("Set the Switch's clock to " + std::to_string(hour) + ":00.", COLOR_BLUE);
}



void log_rng_state(Logger& logger, const BlinkRecovery& recovery){
    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
    logger.log("RNG state: " + recovery.state.to_string(), COLOR_BLUE);
    logger.log("PokeFinder seeds: " + tostr_hex_padded(16, seed0)
        + " " + tostr_hex_padded(16, seed1), COLOR_BLUE);
    logger.log("Found from " + std::to_string(recovery.events) + " rolls. Timing with a tick of "
        + tostr_default(recovery.clock.tick_seconds) + "s.", COLOR_BLUE);
    logger.log("Anchored on advance " + std::to_string(recovery.clock.anchor_advance)
        + "; now at advance " + std::to_string(recovery.clock.advance_at(current_time()))
        + ".", COLOR_BLUE);
}


void number_from_tick_start(BlinkRecovery& recovery, uint8_t player_slot){
    uint8_t humanoids = recovery.clock.humanoids;
    uint64_t shift = (humanoids - player_slot % humanoids) % humanoids;
    if (shift == 0){
        return;
    }
    Xorshift128 rng(recovery.state);
    rng.advance(shift);
    recovery.state = rng.state();
    recovery.clock.anchor_advance -= shift;
}



bool open_pokedex(VideoStream& stream, ProControllerContext& context){
    if (!open_menu_to(stream, context, MenuCursorPosition::POKEDEX)){
        stream.log("Could not move the menu cursor to the Pokedex.", COLOR_ORANGE);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 500ms);
    context.wait_for_all_requests();
    DexListWatcher list(DexListCheck::Open);
    int ret = wait_until(stream, context, 10s, {list});
    if (ret < 0){
        stream.log("The Pokedex list did not come up.", COLOR_ORANGE);
        return false;
    }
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
        stream.log(std::string("The Pokedex list never reached the ")
            + (end == DexListCheck::AtTop ? "top" : "bottom") + ".", COLOR_ORANGE);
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
        stream.log("The Pokedex list is not showing.", COLOR_ORANGE);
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
        //  Scrolls vary by up to about 5%, so they cover 95% of the way and steps finish
        //  the rest. Scrolls slow down after a few hundred in a row, so at most 100.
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
    // Whole trips advance at about 70% of the scrolling rate
    return (uint64_t)(per_second * 0.70 * seconds);
}

void DexHistory::record_open(Logger& logger, int64_t advances, double trip_seconds){
    m_open = std::max<int64_t>(advances, 0);
    m_trip_seconds = trip_seconds;
    m_open_measured = true;
    logger.log("Opening and closing the " + STRING_POKEDEX + " adds " + std::to_string(m_open)
        + " advances. The trip took " + tostr_default(trip_seconds) + "s.", COLOR_BLUE);
}

void DexHistory::record_steps(Logger& logger, size_t steps, int64_t advances, double seconds){
    m_steps_measured = true;
    if (steps == 0){
        return;
    }
    m_per_step = (double)(advances - m_open) / (double)steps;
    m_step_seconds = seconds / (double)steps;
    if (m_per_step <= 0){
        logger.log("The steps added nothing past opening and closing, so steps are not "
            "used. Check that the " + STRING_POKEDEX + " cursor was left on a seen entry, with "
            "the entry below it seen too.", COLOR_ORANGE);
        m_per_step = 0;
        return;
    }
    logger.log("Each step adds " + tostr_default(m_per_step) + " advances and takes "
        + tostr_default(m_step_seconds) + "s.", COLOR_BLUE);
}

void DexHistory::record_scroll(
    Logger& logger, size_t passes, size_t moves, int64_t advances, double seconds
){
    if (passes == 0){
        return;
    }
    double scrolled = (double)(advances - m_open) - per_step() * (double)moves;
    double expected = per_pass() * (double)passes;
    m_scrolls.emplace_back(ScrollSample{passes, scrolled, seconds});
    logger.log("Each scroll adds " + tostr_default(scrolled / (double)passes) + " advances"
        + (expected > 0 ? " (expected " + tostr_default(expected / (double)passes) + ")" : "")
        + " and takes " + tostr_default(seconds / (double)passes) + "s.", COLOR_BLUE);
    //  Fewer than 50 advances per scroll is not worth the trip.
    if (scrolled / (double)passes < 50){
        logger.log("That is too few to be worth scrolling, so only stepping from now on.", COLOR_ORANGE);
        m_too_few = true;
    }
}


//  Leave the blinks: close the dialogue box and stop showing the eye's box, which is
//  covered until the state is found again. Returns when the blinks were left.
static bool leave_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    WallClock& left_at, std::string& failure_reason
){
    if (!close_overworld_dialog(env, context)){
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
//  On success, "recovery" is the new state, and "added" is how many advances the trip added.
//  "new_base" is where the new numbering starts.
//  "away" names where the trip went, for the failure reasons. 
//  If "close_margin" is not 0, the state is first looked for only that close 
//  to where the blinks alone would put it.
//  If "keep_tick_times" is set, the trip was short enough that the old tick times can be trusted, 
//  and they are kept. 
static bool find_state_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config, uint8_t player_slot,
    WallClock left_at, uint64_t search_margin, uint64_t close_margin, bool keep_tick_times,
    const std::string& away,
    BlinkRecovery& recovery, int64_t& added, uint64_t& new_base, std::string& failure_reason
){
    uint8_t humanoids = recovery.clock.humanoids;
    double advances_per_second = humanoids / recovery.clock.tick_seconds;

    if (!return_to_blinks(env, context, eye_box, watchers)){
        failure_reason = "the dialogue box from Plus never came up after " + away;
        return false;
    }

    //  Search from where the state was on leaving, so only this trip's advances are
    //  generated.
    uint64_t search_from = recovery.clock.advance_at(left_at);
    Xorshift128 left_rng(recovery.state);
    left_rng.advance(search_from);
    Xorshift128State left_state = left_rng.state();
    //  Allow up to 240 seconds from coming back to the blinks until the state is found.
    uint64_t search_max = recovery.clock.advance_at(current_time()) - search_from
        + (uint64_t)(240 * advances_per_second)
        + search_margin;

    BlinkRecoveryConfig place_config = blink_config;
    //  With more than one eye, each eye's slot in the tick.
    if (blink_config.slots.size() != watchers.size()){
        place_config.slots = {player_slot};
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
            left_state, 0, search_max, narrow
        );
        if (!placed.success){
            env.log("Could not find the state close to where it was expected ("
                + placed.failure_reason + "). Searching the full range.", COLOR_ORANGE);
            display.reset();
        }
    }
    if (!placed.success){
        placed = reidentify_state_from_blinks(
            env, context, watchers, callbacks, display, place_config,
            left_state, 0, search_max
        );
    }
    if (!placed.success){
        failure_reason = "could not find the state again after " + away
            + ": " + placed.failure_reason;
        return false;
    }

    //  Compare with where the blinks alone would have taken it.
    auto measure = [&](const BlinkRecovery& found) -> bool{
        uint64_t placed_shift = 0;
        if (!advances_between(left_state, found.state, humanoids, placed_shift)){
            failure_reason = "the state found after " + away + " is not the one it started from";
            return false;
        }
        new_base = search_from + placed_shift;
        WallClock now = current_time();
        added = (int64_t)(new_base + found.clock.advance_at(now))
            - (int64_t)recovery.clock.advance_at(now);
        return true;
    };
    if (!measure(placed)){
        return false;
    }

    //  Place the state again from more blinks, over the full range.
    bool placed_again = false;
    auto place_again = [&](const std::string& why) -> bool{
        env.log(why + ", so the state is placed again from more blinks.", COLOR_ORANGE);
        uint64_t first_base = new_base;
        display.reset();
        uint64_t wide_max = recovery.clock.advance_at(current_time()) - search_from
            + (uint64_t)(240 * advances_per_second) + search_margin;
        BlinkRecovery again = reidentify_state_from_blinks(
            env, context, watchers, callbacks, display, place_config,
            left_state, 0, wide_max
        );
        if (!again.success || !measure(again)){
            failure_reason = "could not place the state again after " + away
                + (again.success ? "" : ": " + again.failure_reason);
            return false;
        }
        placed = again;
        placed_again = true;
        env.log(new_base == first_base
            ? std::string("Placed again in the same place.")
            : "Placed again " + std::to_string((int64_t)new_base - (int64_t)first_base)
                + " advance(s) from the first placement, which is used instead.",
            COLOR_ORANGE);
        return true;
    };

    //  After reopening the registered item menu, the clocks give a rough count of the advances added. 
    //  If the count from the blinks and the count from the clocks disagree by at least 2, 
    //  place the state again from more blinks.
    if (close_margin > 0 && humanoids > 1){
        int64_t h = humanoids;
        int64_t difference = (((int64_t)(new_base % humanoids) - added) % h + h) % h;
        if (difference > h / 2){
            difference -= h;
        }
        if (std::abs(difference) >= 2 && !place_again(
            "The blinks put the shift at " + std::to_string(new_base % humanoids)
                + " but the clocks at about " + std::to_string(added)
        )){
            return false;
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
            if (!place_again("The new blinks put the ticks " + tostr_fixed(-move, 3)
                + "s off the times from before " + away
            )){
                return false;
            }
            move = tick_move();
        }
        //  Still further off than 0.1s, something went wrong, and the new times are used.
        if (std::abs(move) <= 0.1){
            placed.clock.anchor_time += std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(move)
            );
            env.log("Kept the tick times from before " + away + ". The new blinks put them "
                + tostr_fixed(-move, 3) + "s off.", COLOR_BLUE);
        }else{
            env.log("The new blinks put the ticks " + tostr_fixed(-move, 3) + "s off the times "
                "from before " + away + ", which is too far to be noise, so the new times are "
                "used.", COLOR_ORANGE);
        }
    }

    recovery = placed;
    return true;
}


bool dex_scroll_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config, uint8_t player_slot,
    size_t passes, size_t pair_entry, uint64_t search_margin,
    BlinkRecovery& recovery, uint64_t& new_base, int64_t& added,
    size_t& done, size_t& moves, double& scroll_seconds, std::string& failure_reason
){
    done = 0;
    moves = 0;
    WallClock left_at;
    if (!leave_blinks(env, context, watchers, left_at, failure_reason)){
        return false;
    }
    if (!open_pokedex(env.console, context)){
        failure_reason = "could not open the " + STRING_POKEDEX;
        return false;
    }
    WallClock scroll_start = current_time();
    bool positioned = false;
    done = scroll_pokedex(env.console, context, passes, positioned);
    //  End at the top, so the step pair can be found from there.
    if (done > 0){
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && !DexListDetector::at_top(frame)){
            if (scroll_to(env.console, context, DexListCheck::AtTop)){
                done++;
            }
        }
    }
    scroll_seconds = seconds_since(scroll_start);
    //  From the top, down to the upper entry of the step pair.
    for (size_t c = 1; c < pair_entry; c++){
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 500ms);
        moves++;
    }
    //  Back to the menu, then out of it.
    pbf_press_button(context, BUTTON_B, 160ms, 2000ms);
    pbf_press_button(context, BUTTON_B, 160ms, 1500ms);
    context.wait_for_all_requests();
    if (done == 0){
        failure_reason = "could not scroll the " + STRING_POKEDEX;
        return false;
    }

    if (!find_state_again(
        env, context, eye_box, watchers, callbacks, display, blink_config, player_slot,
        left_at, search_margin, 0, false, "the " + STRING_POKEDEX,
        recovery, added, new_base, failure_reason
    )){
        return false;
    }
    env.log(
        "Scrolled the " + STRING_POKEDEX + " " + std::to_string(done) + " time(s) in "
        + tostr_default(scroll_seconds) + "s" + (positioned ? ", after moving the list to the top" : "")
        + ", and moved down " + std::to_string(moves) + " entries to the step pair: "
        + std::to_string(added) + " advances more than the blinks alone.",
        COLOR_BLUE
    );
    env.log("RNG state: " + recovery.state.to_string()
        + ". Advances are counted from here from now on.", COLOR_BLUE);
    return true;
}


bool dex_step_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config, uint8_t player_slot,
    size_t steps, std::chrono::milliseconds step_wait, bool& on_first, uint64_t search_margin,
    BlinkRecovery& recovery, uint64_t& new_base, int64_t& added, double& step_seconds,
    std::string& failure_reason
){
    WallClock left_at;
    if (!leave_blinks(env, context, watchers, left_at, failure_reason)){
        return false;
    }
    if (!open_pokedex(env.console, context)){
        failure_reason = "could not open the " + STRING_POKEDEX;
        return false;
    }
    //  Let the first entry finish loading before stepping.
    pbf_wait(context, 1000ms);
    context.wait_for_all_requests();
    //  Down from the upper entry, up from the lower one.
    WallClock step_start = current_time();
    for (size_t c = 0; c < steps; c++){
        pbf_press_dpad(context, on_first ? DPAD_DOWN : DPAD_UP, 80ms, step_wait);
        on_first = !on_first;
    }
    context.wait_for_all_requests();
    step_seconds = seconds_since(step_start);
    //  Back to the menu, then out of it.
    pbf_press_button(context, BUTTON_B, 160ms, 2000ms);
    pbf_press_button(context, BUTTON_B, 160ms, 1500ms);
    context.wait_for_all_requests();

    if (!find_state_again(
        env, context, eye_box, watchers, callbacks, display, blink_config, player_slot,
        left_at, search_margin, 0, false, "the " + STRING_POKEDEX,
        recovery, added, new_base, failure_reason
    )){
        return false;
    }
    env.log(
        "Stepped between two " + STRING_POKEDEX + " entries " + std::to_string(steps)
        + " time(s) in " + tostr_default(step_seconds) + "s: " + std::to_string(added)
        + " advances more than the blinks alone"
        + (steps > 0 ? ", " + tostr_default((double)added / (double)steps) + " per step" : "")
        + ".",
        COLOR_BLUE
    );
    env.log("RNG state: " + recovery.state.to_string()
        + ". Advances are counted from here from now on.", COLOR_BLUE);
    return true;
}


bool reopen_blinks_trip(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& blink_config, uint8_t player_slot, size_t reopens,
    BlinkRecovery& recovery, uint64_t& new_base, std::string& failure_reason
){
    //  Close the box with its last B press and open the menu again immediately
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        watcher->hide_tracking_box();
    }
    const AdvanceClock old_clock = recovery.clock;
    context.wait_for_all_requests();
    WallClock left_at = current_time();
    WallClock last_close = left_at;
    //  The last B press on the box, then straight on to Plus.
    pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    //  The last reopen is done while finding the state again.
    for (size_t c = 1; c < reopens; c++){
        if (!open_player_blinks(env, context, eye_box)){
            failure_reason = "the dialogue box from Plus never came up while reopening the "
                "registered item menu";
            return false;
        }
        pbf_wait(context, 1000ms);
        context.wait_for_all_requests();
        last_close = current_time();
        pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    }
    //  Where in the tick the box was closed, to compare against how attempts land.
    env.log(
        "Closed the box for the first reopen " + tostr_fixed(old_clock.seconds_since_tick(left_at), 3)
        + "s after a tick, and for the last " + tostr_fixed(old_clock.seconds_since_tick(last_close), 3)
        + "s after one (ticks are " + tostr_fixed(old_clock.tick_seconds, 3) + "s).",
        COLOR_BLUE
    );

    int64_t added = 0;
    if (!find_state_again(
        env, context, eye_box, watchers, callbacks, display, blink_config, player_slot,
        //  Search 1000 past the expected advances.
        left_at, 1000, 30 + 2 * (uint64_t)reopens, true,
        "reopening the registered item menu",
        recovery, added, new_base, failure_reason
    )){
        return false;
    }
    uint8_t humanoids = recovery.clock.humanoids;
    env.log(
        "Reopened the registered item menu " + std::to_string(reopens) + " time(s): the "
        "ticks moved by " + std::to_string(humanoids == 0 ? 0 : new_base % humanoids)
        + " advance(s) out of " + std::to_string(humanoids) + " (expected "
        + std::to_string(humanoids == 0 ? 0 : reopens % humanoids) + ", and about "
        + std::to_string(added) + " more than the blinks alone).",
        COLOR_BLUE
    );
    env.log("RNG state: " + recovery.state.to_string()
        + ". Advances are counted from here from now on.", COLOR_BLUE);
    return true;
}



BattleShinyCheck check_battle_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool wild, std::chrono::seconds timeout, bool use_sound,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> details,
    bool take_video
){
    DoublesShinyDetection wild_result;
    ShinyDetectionResult own_result;
    detect_shiny_battle(
        env, env.console, context,
        wild_result, own_result,
        error_notification,
        wild ? WILD_POKEMON : YOUR_POKEMON,
        timeout,
        use_sound
    );
    const ShinyDetectionResult& result = wild
        ? static_cast<const ShinyDetectionResult&>(wild_result)
        : own_result;

    BattleShinyCheck check;
    check.known = result.shiny_type != ShinyType::UNKNOWN;
    check.shiny = is_likely_shiny(result.shiny_type);
    if (!check.shiny){
        return check;
    }
    send_program_notification(
        env, shiny_notification,
        COLOR_STAR_SHINY, title,
        std::move(details),
        "", result.get_best_screenshot()
    );
    if (take_video){
        pbf_wait(context, 5000ms);
        pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 5000ms);
        context.wait_for_all_requests();
    }
    return check;
}


void send_hit_notification(
    SingleSwitchProgramEnvironment& env, EventNotificationOption& notification,
    const std::string& title, uint64_t advance, const std::string& details
){
    VideoSnapshot screen = env.console.video().snapshot();
    send_program_notification(
        env, notification, COLOR_GREEN, title,
        {{"Advance", std::to_string(advance)}, {"Details", details}},
        "", screen ? (ImageViewRGB32)screen : ImageViewRGB32()
    );
}


bool catch_wild(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug, std::string& failure_reason
){
    CatchResults thrown = throw_balls(env.console, context, language, ball_slug, 999);
    switch (thrown.result){
    case CatchResult::OUT_OF_BALLS:
        failure_reason = "out of balls";
        return false;
    case CatchResult::CANNOT_THROW_BALL:
        failure_reason = "a ball could not be thrown";
        return false;
    case CatchResult::BALL_LIMIT_REACHED:
        failure_reason = "the ball limit was reached";
        return false;
    case CatchResult::OWN_FAINTED:
        failure_reason = "the lead fainted";
        return false;
    case CatchResult::TIMED_OUT:
        failure_reason = "throwing balls timed out";
        return false;
    default:;
    }

    //  Skip post-catch stuff.
    bool answered = false;
    for (size_t c = 0; c < 20; c++){
        context.wait_for_all_requests();
        EndBattleWatcher end_battle;
        SelectionArrowFinder question(env.console.overlay(), {0.50, 0.62, 0.40, 0.18}, COLOR_YELLOW);
        Milliseconds mash = answered ? 10000ms : 60000ms;
        int ret = run_until<ProControllerContext>(
            env.console, context,
            [mash](ProControllerContext& context){
                pbf_mash_button(context, BUTTON_B, mash);
            },
            {end_battle, question}
        );
        if (ret == 0 || (ret < 0 && answered)){
            pbf_wait(context, 2000ms);
            context.wait_for_all_requests();
            return true;
        }
        if (ret < 0){
            failure_reason = "the battle never ended after the catch";
            return false;
        }
        env.log("A yes/no question came up after the catch. Answering no.");
        pbf_wait(context, 500ms);
        pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
        pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
        answered = true;
    }
    failure_reason = "too many questions after the catch";
    return false;
}



void log_landing(Logger& logger, uint64_t target_advance, uint64_t landed_advance){
    if (landed_advance == target_advance){
        logger.log("Landed on advance " + std::to_string(target_advance) + ", as aimed.",
            COLOR_BLUE);
        return;
    }
    bool late = landed_advance > target_advance;
    uint64_t off = late ? landed_advance - target_advance : target_advance - landed_advance;
    logger.log(
        "Landed on advance " + std::to_string(landed_advance) + " instead of "
        + std::to_string(target_advance) + " — " + (late ? "late by " : "early by ")
        + std::to_string(off) + " advance(s).",
        COLOR_ORANGE
    );
}



AdvancesCorrection::AdvancesCorrection(size_t minimum_samples, double threshold)
    : m_minimum_samples(minimum_samples)
    , m_threshold(threshold)
{}

void AdvancesCorrection::reset(int64_t value){
    m_value = value;
    m_offsets.clear();
}

bool AdvancesCorrection::record(Logger& logger, int64_t offset, uint8_t humanoids, bool enabled){
    //  Keep only the part within a tick, from -(ticks/2 - 1) to ticks/2.
    if (humanoids > 1){
        int64_t ticks = humanoids;
        offset = ((offset % ticks) + ticks) % ticks;
        if (offset > ticks / 2){
            offset -= ticks;
        }
    }
    m_offsets.emplace_back(offset);
    if (!enabled || m_offsets.size() < m_minimum_samples){
        return false;
    }
    double mean = 0;
    for (int64_t o : m_offsets){
        mean += (double)o;
    }
    mean /= (double)m_offsets.size();
    if (std::abs(mean) < m_threshold){
        return false;
    }
    int64_t shift = (int64_t)std::llround(mean);
    if (shift == 0){
        return false;
    }
    m_value += shift;
    logger.log(
        std::to_string(m_offsets.size()) + " measured attempt(s) landed "
        + tostr_fixed(mean, 2) + " advance(s) off on average, so the correction moves by "
        + std::to_string(shift) + " to " + std::to_string(m_value) + ". Set \"Advances "
        "Correction\" to " + std::to_string(m_value) + " to start from it next time.",
        COLOR_BLUE
    );
    m_offsets.clear();
    return true;
}


}
}
}
