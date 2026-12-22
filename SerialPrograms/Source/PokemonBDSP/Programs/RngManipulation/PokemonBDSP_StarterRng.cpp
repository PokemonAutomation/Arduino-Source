/*  BDSP Starter RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <cmath>
#include <memory>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkHold.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTargets.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_StarterRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


//  The starter picked in the option, which lists them by slug.
static BdspStarter starter_from_slug(const std::string& slug){
    if (slug == "chimchar"){
        return BdspStarter::Chimchar;
    }
    if (slug == "piplup"){
        return BdspStarter::Piplup;
    }
    return BdspStarter::Turtwig;
}


StarterRng_Descriptor::StarterRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StarterRng",
        STRING_POKEMON + " BDSP", "Starter RNG",
        "",
        "Starter RNG manipulation using blinks.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct StarterRng_Descriptor::Stats : public StatsTracker{
    Stats()
        : resets(m_stats["Resets"])
        , missed(m_stats["Missed"])
        , hits(m_stats["Hit"])
        , shinies(m_stats["Shiny"])
        , errors(m_stats["Errors"])
    {
        m_display_order.emplace_back("Resets");
        m_display_order.emplace_back(Stat("Missed", HIDDEN_IF_ZERO));
        m_display_order.emplace_back(Stat("Hit", HIDDEN_IF_ZERO));
        m_display_order.emplace_back(Stat("Shiny", HIDDEN_IF_ZERO));
        m_display_order.emplace_back(Stat("Errors", HIDDEN_IF_ZERO));
    }
    std::atomic<uint64_t>& resets;
    std::atomic<uint64_t>& missed;
    std::atomic<uint64_t>& hits;
    std::atomic<uint64_t>& shinies;
    std::atomic<uint64_t>& errors;
};
std::unique_ptr<StatsTracker> StarterRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


StarterRng::StarterRng()
    : LANGUAGE(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , START_POINT(
        "<b>Start point:</b><br>"
        "Where you have saved your game. Starting from the bedroom makes it possible to skip advances quickly.",
        {
            {BdspStartPoint::Bedroom,   "bedroom",   "Bedroom"},
            {BdspStartPoint::Lakefront, "lakefront", "Verity Lakefront"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspStartPoint::Bedroom
    )
    , STARTER(
        "<b>Starter:</b><br>",
        std::vector<std::string>{"turtwig", "chimchar", "piplup"},
        "turtwig"
    )
    , FILTERS(
        "<b>Stop Conditions:</b><br>"
        "If the " + STRING_POKEMON + " matches any one of these filters, the program will "
        "stop.<br>",
        StatsHuntMiscFeatureFlags{
            /*action*/ false, /*shiny*/ true, /*gender*/ true, /*nature*/ true
        }
    )
    , ADVANCES_CORRECTION(
        "<b>Advances Correction:</b><br>"
        "Raise this if attempts keep coming out late, and lower it if they come out early.",
        LockMode::LOCK_WHILE_RUNNING,
        0, -20, 20
    )
    , AUTO_CORRECT(
        "<b>Correct automatically:</b><br>"
        "Change the correction above during the run when several attempts in a row come out early or late. "
        "The current value is shown under Target.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , COLLECTION_DISPLAY(true)
    , MAX_RESETS(
        "<b>Maximum resets:</b><br>"
        "Set this to zero to keep going until a target is hit.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 1000
    )
    , MAX_TARGET_WAIT_MINUTES(
        "<b>Wait at most (minutes) for a target:</b><br>"
        "Time limit for waiting at Verity Lake. Rarer targets will require longer "
        "wait times.",
        LockMode::LOCK_WHILE_RUNNING,
        30, 5, 1440
    )
    , MAX_SKIP_MINUTES(
        "<b>Skip at most (minutes):</b><br>"
        "Time limit for skipping advances in Twinleaf Town.",
        LockMode::LOCK_WHILE_RUNNING,
        30, 5, 1440
    )
    , TAKE_VIDEO(
        "<b>Take Video:</b><br>"
        "Record a video when the shiny is found.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT(
        "Starter Target Hit",
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATION_SHINY(
        "Shiny Starter",
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATIONS({
        &NOTIFICATION_HIT,
        &NOTIFICATION_SHINY,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_RECOVERABLE,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(START_POINT);
    PA_ADD_OPTION(STARTER);
    PA_ADD_OPTION(FILTERS);
    PA_ADD_OPTION(ADVANCES_CORRECTION);
    PA_ADD_OPTION(AUTO_CORRECT);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);
    PA_ADD_OPTION(MAX_RESETS);
    PA_ADD_OPTION(MAX_TARGET_WAIT_MINUTES);
    PA_ADD_OPTION(MAX_SKIP_MINUTES);
    PA_ADD_OPTION(TAKE_VIDEO);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);

    START_POINT.add_listener(*this);
    StarterRng::on_config_value_changed(this);
}


void StarterRng::on_config_value_changed(void*){
    MAX_SKIP_MINUTES.set_visibility(
        START_POINT == BdspStartPoint::Bedroom
            ? ConfigOptionState::ENABLED
            : ConfigOptionState::HIDDEN
    );
}


BdspSkipResult StarterRng::skip_advances_from_bedroom(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context
){
    BdspSkipResult skip;
    const BdspRngTargetInfo& target_info = bdsp_rng_target_info(BdspRngTarget::Starter);

    //  Expected wait duration at the lake after a long skip, with the player and Barry blinking
    double longest_skip = MAX_SKIP_MINUTES * BDSP_SKIP_ADVANCES_PER_MINUTE;
    double lake_minutes = bdsp_lake_advances_needed(longest_skip)
        * GameSettings::instance().BLINK_TICK_SECONDS / (2 * 60.0);
    if (lake_minutes > MAX_TARGET_WAIT_MINUTES){
        throw UserSetupError(env.logger(),
            "The skip limit can leave up to " + tostr_fixed(lake_minutes, 1)
            + " minutes of waiting at the lake. Raise the target wait to at least "
            + std::to_string((uint16_t)std::ceil(lake_minutes)) + " minutes, or lower the skip limit."
        );
    }

    env.log("Starting in the bedroom.");
    pbf_press_button(context, BUTTON_A, 100ms, 2000ms); //  open dialogue box
    context.wait_for_all_requests();

    //  The dialogue box being up is what holds the player still to be watched.
    BlinkSceneConfig scene = dialog_blink_scene(5);

    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;
    std::string watch_failure;
    if (!wait_and_watch_eyes(
        env, context, bedroom_eyes(), scene, "Bedroom blinks",
        watchers, callbacks, watch_failure
    )){
        throw UserSetupError(env.logger(),
            "Could not watch the player's eye in the bedroom: " + watch_failure
            + ". Save the game in the bedroom, where A opens a dialogue box."
        );
    }

    BlinkRecoveryConfig bedroom_config;
    bedroom_config.humanoids = 1;
    bedroom_config.slots = eye_slots(bedroom_eyes());

    BlinkRecovery recovery = recover_state_or_find_eyes_again(
        env, context, bedroom_eyes(), watchers, callbacks, COLLECTION_DISPLAY, bedroom_config
    );
    //  Done watching: remove the eye's overlay box now rather than when this returns.
    callbacks.clear();
    watchers.clear();
    if (!recovery.success){
        skip.failure_reason = "could not determine the RNG state in the bedroom: "
            + recovery.failure_reason;
        return skip;
    }
    skip.state = recovery.state;
    env.log("Bedroom RNG state: " + recovery.state.to_string(), COLOR_BLUE);
    STATE_DISPLAY.set_state(recovery.state, recovery.clock.anchor_advance);

    //  take into account remaining navigation time and the desired buffer
    uint64_t soonest = recovery.clock.advance_at(current_time())
        + (uint64_t)BDSP_SKIP_NAVIGATION_ADVANCES + bdsp_skip_buffer(0);
    uint64_t furthest = soonest
        + (uint64_t)(MAX_SKIP_MINUTES * BDSP_SKIP_ADVANCES_PER_MINUTE);

    BdspStaticSearcher searcher(recovery.state, target_info.pokemon, 0);
    BdspRngFilterSnapshot filters = FILTERS.make_snapshot();
    std::vector<BdspRngHit> hits = searcher.scan(
        soonest, furthest,
        [&filters](const BdspPokemonResult& result){ return bdsp_filter_wants(filters, result); },
        true, &context
    );
    if (hits.empty()){
        skip.failure_reason = "no target within " + std::to_string((uint16_t)MAX_SKIP_MINUTES)
            + " minutes of skipping";
        return skip;
    }
    const BdspRngHit& hit = hits[0];
    skip.target_advance = hit.advances;
    BdspTargetInfo target(STARTER.slug(), hit.result);
    TARGET_DISPLAY.set_target(target, STATE_DISPLAY.from_first_state(hit.advances));

    uint64_t start = recovery.clock.advance_at(current_time());

    //  The buffer depends on how far the skip runs, so size it from the raw distance.
    double raw_skip = (double)hit.advances - (double)start - BDSP_SKIP_NAVIGATION_ADVANCES;
    uint64_t buffer = bdsp_skip_buffer(raw_skip);
    double to_skip = raw_skip - (double)buffer;
    if (to_skip < 0){
        to_skip = 0;
    }
    double wait_seconds = to_skip * 60 / BDSP_SKIP_ADVANCES_PER_MINUTE;
    skip.buffer = buffer;

    log_target(env.logger(), "Target", hit.advances, target);
    env.log("Skipping " + std::to_string((uint64_t)to_skip) + " advances ("
        + tostr_fixed(wait_seconds, 1) + "s in Twinleaf Town).", COLOR_BLUE);

    navigate_bedroom_to_skip_spot(env.logger(), context);

    WallClock leave_at = current_time() + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(wait_seconds)
    );
    //  If the walk took longer than the skip, leave right away.
    context.wait_for_all_requests();
    context.wait_until(leave_at);

    navigate_skip_spot_to_lakefront(env.logger(), context);
    skip.success = true;
    return skip;
}


struct StarterRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspRngFilterSnapshot filters;
    BdspStarter starter = BdspStarter::Turtwig;
    BdspSkipResult skip;

    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;

    BlinkRecoveryConfig blink_config;
    BlinkRecovery recovery;

    double lead_seconds = 0;    //  the soonest a press can be, from leaving the blinks
    StarterTimeline timeline;       //  with the correction applied
    TargetSelectionResult selection;
    //  False if the clock could not be confirmed just before the press.
    bool clock_trusted = true;

    std::string failure;
};


bool StarterRng::watch_lake_eyes(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    navigate_to_lake_blinks(env.logger(), context);

    //  The rival's dialogue box being up is what says the pair have stopped walking.
    return wait_and_watch_eyes(
        env, context, lake_eyes(), dialog_blink_scene(10), "Lake blinks",
        attempt.watchers, attempt.callbacks, attempt.failure
    );
}


bool StarterRng::solve_lake_state(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    const BdspSkipResult& skip = attempt.skip;

    BlinkRecoveryConfig& blink_config = attempt.blink_config;
    //  The player and Barry.
    blink_config.humanoids = 2;
    blink_config.slots = eye_slots(lake_eyes());

    BlinkRecovery& recovery = attempt.recovery;
    if (skip.success){
        //  The bedroom state is known and the skip bounds how far it has run,
        //  so a few blinks can place it.
        //  Advances stay numbered from the bedroom state.
        env.log("Bedroom state known, so placing it from a few blinks rather than solving.",
            COLOR_BLUE);
        recovery = reidentify_state_from_blinks(
            env, context, attempt.watchers, attempt.callbacks, COLLECTION_DISPLAY, blink_config,
            skip.state, 0, skip.target_advance + 200000
        );
        if (!recovery.success){
            env.log("Could not place the bedroom state (" + recovery.failure_reason
                + "), so solving from scratch instead.", COLOR_ORANGE);
        }
    }
    if (!recovery.success){
        recovery = recover_state_or_find_eyes_again(
            env, context, lake_eyes(), attempt.watchers, attempt.callbacks, COLLECTION_DISPLAY, blink_config
        );
    }
    if (!recovery.success){
        attempt.failure = "could not determine the RNG state: " + recovery.failure_reason;
        return false;
    }

    log_rng_state(env.logger(), recovery);
    STATE_DISPLAY.set_state(recovery.state, recovery.clock.anchor_advance);
    return true;
}


bool StarterRng::choose_target(SingleSwitchProgramEnvironment& env, Attempt& attempt){
    const BdspRngTargetInfo& target_info = bdsp_rng_target_info(BdspRngTarget::Starter);
    const BlinkRecovery& recovery = attempt.recovery;

    NavigationTimings timings;
    timings.ready_seconds = seconds_from_briefcase_to_starly_ready();
    timings.move_seconds = seconds_to_move_to_starter(attempt.starter) + 0.25;  //  small buffer
    timings.prompt_seconds = seconds_from_select_to_confirm();
    timings.guard_seconds = 0.30;

    //  A press cannot be sooner than the walk to the pre-briefcase position takes
    attempt.lead_seconds = seconds_to_pre_briefcase() + 15;
    uint64_t lead_advances = (uint64_t)(
        attempt.lead_seconds * recovery.clock.humanoids / recovery.clock.tick_seconds
    ) + 1;

    attempt.timeline = StarterTimeline{};
    attempt.timeline.advances_after_accept = (uint32_t)m_correction.apply(attempt.timeline.advances_after_accept);

    TargetSearchRequest search;
    search.state = recovery.state;
    search.timeline = attempt.timeline;
    search.timings = timings;
    search.pokemon = target_info.pokemon;
    search.humanoids = recovery.clock.humanoids;
    search.tick_seconds = recovery.clock.tick_seconds;
    search.first_press = recovery.clock.advance_at(current_time()) + lead_advances;
    search.window_advances = (uint64_t)(
        (double)MAX_TARGET_WAIT_MINUTES * 60 * recovery.clock.humanoids / recovery.clock.tick_seconds
    );
    search.max_schedules = 8;
    const BdspRngFilterSnapshot& filters = attempt.filters;
    search.wanted = [&filters](const BdspPokemonResult& result){ return bdsp_filter_wants(filters, result); };

    attempt.selection = select_target(search);
    const TargetSelectionResult& selection = attempt.selection;
    if (!selection.success){
        attempt.failure = selection.failure_reason;
        return false;
    }

    double wait_seconds = std::chrono::duration_cast<std::chrono::duration<double>>(
        recovery.clock.time_of_advance(selection.press_advance) - current_time()
    ).count();
    BdspTargetInfo target(STARTER.slug(), selection.target);
    log_target(env.logger(), "Target", selection.target_advance, target);
    env.log("Pressing at advance " + std::to_string(selection.press_advance) + ", in "
        + tostr_default(wait_seconds) + "s.", COLOR_BLUE);
    TARGET_DISPLAY.set_target(target, STATE_DISPLAY.from_first_state(selection.target_advance));
    return true;
}


//  Wait until it is nearly time for the first press.
//  False if the state moved meanwhile, so a target must be chosen again.
bool StarterRng::hold_for_press(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    HoldResult hold = hold_and_reanchor(
        env, context, attempt.watchers, attempt.callbacks, attempt.recovery, attempt.blink_config,
        attempt.selection.press_advance, attempt.lead_seconds, STATE_DISPLAY
    );
    if (hold.outcome == HoldOutcome::StateMoved){
        log_rng_state(env.logger(), attempt.recovery);
        STATE_DISPLAY.rebase(hold.new_base);
        STATE_DISPLAY.set_advances(attempt.recovery.clock.anchor_advance);
        return false;
    }
    attempt.clock_trusted = hold.outcome == HoldOutcome::Ready;
    return true;
}


bool StarterRng::run_timeline(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    const TargetSelectionResult& selection = attempt.selection;
    const PressSchedule& schedule = selection.schedule;
    uint64_t press_advance = selection.press_advance;

    //  Done watching: remove the eyes' overlay boxes before walking away.
    attempt.callbacks.clear();
    attempt.watchers.clear();

    navigate_to_pre_briefcase(env, context);

    //  The first press. The rest of the timeline is timed from it.
    WallClock briefcase_time = attempt.recovery.clock.press_time(press_advance);

    env.log("Timeline starts at advance " + std::to_string(press_advance) + ".", COLOR_BLUE);

    if (!wait_until_moment(context, env.logger(), briefcase_time)){
        attempt.failure = "the briefcase press moment passed before it could be sent";
        return false;
    }
    if (!issue_starter_sequence(
        context, attempt.starter,
        schedule.starly_seconds, schedule.select_seconds, schedule.confirm_seconds,
        attempt.failure
    )){
        return false;
    }
    return true;
}


BdspAttemptOutcome StarterRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    StarterRng_Descriptor::Stats& stats = env.current_stats<StarterRng_Descriptor::Stats>();
    const BdspRngTargetInfo& target_info = bdsp_rng_target_info(BdspRngTarget::Starter);
    const TargetSelectionResult& selection = attempt.selection;
    BdspTargetInfo target(STARTER.slug(), selection.target);
    uint64_t target_advance = selection.target_advance;

    BattleShinyCheck shiny = check_battle_shiny(
        env, context, false, 30s, true,
        NOTIFICATION_ERROR_RECOVERABLE, NOTIFICATION_SHINY, "Shiny Starter",
        STATE_DISPLAY.notification_fields(target_advance), target,
        TAKE_VIDEO
    );
    if (record_shiny(env.logger(), shiny.shiny, target.pokemon, stats.shinies, stats.hits)){
        return BdspAttemptOutcome::Hit;
    }

    BdspObservedPokemon observed;
    if (!clear_starter_battle(env, context)){
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }
    if (!navigate_to_party_summary(env, context, 1)){
        env.log("Could not reach the starter's summary, so this attempt says nothing about timing.",
            COLOR_ORANGE);
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }
    read_open_summary(env, context, LANGUAGE, false, shiny.known, observed);
    const RngStats* species = bdsp_rng_stats().get_nothrow(STARTER.slug());
    if (species == nullptr){
        throw InternalProgramError(
            &env.logger(), PA_CURRENT_FUNCTION, "No species data for " + STARTER.slug() + "."
        );
    }
    observed.base_stats = species->base_stats;
    observed.level = 5;

    BdspActualAdvance actual = identify_actual_advance(
        attempt.recovery.state, target_info.pokemon, target_advance, 20, observed
    );
    if (actual.success){
        //  The final presses are timed in seconds rather than ticks, so every advance counts.
        update_correction(
            env.logger(), m_correction, TARGET_DISPLAY, target_advance, actual,
            1, attempt.clock_trusted, AUTO_CORRECT
        );
    }
    return judge_attempt(
        env, NOTIFICATION_HIT, "Starter Target Hit", STATE_DISPLAY,
        stats.hits, stats.missed,
        actual, observed, target_advance, target,
        [&](uint64_t advance, BdspTargetInfo& made){
            BdspStaticSearcher searcher(attempt.recovery.state, target_info.pokemon, 0);
            made = BdspTargetInfo(STARTER.slug(), searcher.generate(advance));
            return bdsp_filter_wants(attempt.filters, made.pokemon);
        }
    );
}


BdspAttemptOutcome StarterRng::run_attempt(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context
){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    Attempt attempt(FILTERS.make_snapshot());
    attempt.starter = starter_from_slug(STARTER.slug());
    if (START_POINT == BdspStartPoint::Bedroom){
        attempt.skip = skip_advances_from_bedroom(env, context);
        if (!attempt.skip.success){
            return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.skip.failure_reason);
        }
    }

    if (!watch_lake_eyes(env, context, attempt)
        || !solve_lake_state(env, context, attempt)
    ){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    do{
        if (!choose_target(env, attempt)){
            return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
        }
    }while (!hold_for_press(env, context, attempt));
    if (!run_timeline(env, context, attempt)){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void StarterRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StarterRng_Descriptor::Stats& stats = env.current_stats<StarterRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    m_correction.reset(ADVANCES_CORRECTION);
    TARGET_DISPLAY.set_correction(m_correction.value());

    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    bool hit = run_reset_loop(
        env, context, loop, stats.resets, stats.errors,
        [&]{ return run_attempt(env, context); }
    );

    env.update_stats();
    if (!hit){
        send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH, "Reached the reset limit.");
    }
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}




}
}
}
