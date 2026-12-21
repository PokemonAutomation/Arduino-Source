/*  BDSP Static RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/StaticGlobals.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngExecution.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTargets.h"
#include "PokemonBDSP_MapTransition.h"
#include "PokemonBDSP_StaticRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  Interact with the Pokemon this long before the press, then keep watching the blinks with its dialogue box up.
//  The blinks then show how many rolls the interaction added.
const double INTERACT_AHEAD_SECONDS = 45;
//  The press is planned once it is this far away, leaving time to interact before it.
//  Further ahead, the guesses split at each of the Pokemon's blinks near a tick, and grow too many to follow.
const double PLAN_AHEAD_SECONDS = 55;
//  With the dialogue box up, the blinks are left this long before the A press that starts the battle.
const double PRESS_LEAD_SECONDS = 0.5;


static WallDuration to_duration(double seconds){
    return std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(seconds));
}

static double seconds_between(WallClock from, WallClock to){
    return std::chrono::duration<double>(to - from).count();
}

//  The odds of a moment, and how many guesses they come from at that moment.
static std::string odds_text(const PokemonSceneMoment& moment){
    return tostr_fixed(100 * moment.odds, 0) + "% odds (" + std::to_string(moment.agreeing)
        + " of " + std::to_string(moment.guesses) + " ways the " + STRING_POKEMON + "'s blinks could go by then)";
}



StaticRng_Descriptor::StaticRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StaticRng",
        STRING_POKEMON + " BDSP", "Static RNG",
        "",
        "RNG manipulation for " + STRING_POKEMON + " met in the overworld: Azelf at Lake Valor or Uxie at Lake Acuity.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct StaticRng_Descriptor::Stats : public StatsTracker{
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
std::unique_ptr<StatsTracker> StaticRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


StaticRng::StaticRng()
    : LANGUAGE(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , POKEMON(
        "<b>" + STRING_POKEMON + ":</b><br>"
        "Save the game outside the cave it is in, with the eye box below on the player's eye.",
        {
            {BdspRngTarget::Azelf,  "azelf",    "Azelf (Lake Valor)"},
            {BdspRngTarget::Uxie,   "uxie",     "Uxie (Lake Acuity)"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspRngTarget::Azelf
    )
    , LEAD(
        "<b>Lead " + STRING_POKEMON + "'s ability:</b>",
        {
            {BdspStaticLead::None,          "none",         "None of these"},
            {BdspStaticLead::Synchronize,   "synchronize",  "Synchronize"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspStaticLead::None
    )
    , SYNCHRONIZE_NATURE(
        "<b>Synchronize nature:</b>",
        bdsp_nature_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , FILTERS(
        "<b>Stop Conditions:</b><br>"
        "If the " + STRING_POKEMON + " matches any one of these filters, the program will "
        "stop.<br>",
        StatsHuntMiscFeatureFlags{
            /*action*/ false, /*shiny*/ true, /*gender*/ true, /*nature*/ true
        }
    )
    , EYE_BOX(
        "Eye Box (outside the cave)",
        LockMode::LOCK_WHILE_RUNNING,
        BoxOption::EnableMode::ALWAYS_ENABLED,
        false,
        {0.475, 0.440, 0.025, 0.045}
    )
    , DRAW_EYE_BOX(
        "<b>Draw the eye box outside the cave when the program starts:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , USE_EYE_BOX("Eye Box Ready")
    , BALL_SELECT(
        "<b>Ball to catch with:</b><br>"
        "Used to catch each " + STRING_POKEMON + " that is not shiny, so its stats can be read "
        "to use for calibration. Since the game is reset afterward, this does not use up the ball.",
        LockMode::LOCK_WHILE_RUNNING,
        "master-ball"
    )
    , ADVANCES_CORRECTION(
        "<b>Advances Correction:</b><br>"
        "Raise this if attempts keep landing late, and lower it if they land early.",
        LockMode::LOCK_WHILE_RUNNING,
        0, -100, 60
    )
    , AUTO_CORRECT(
        "<b>Correct automatically:</b><br>"
        "Change the correction above during the run when several attempts in a row land early or late. "
        "The current value is shown under Target.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , DEX_SCROLLING(
        "<b>Scroll the " + STRING_POKEDEX + " to reach far targets:</b><br>"
        "Next to the " + STRING_POKEMON + ", the " + STRING_POKEDEX + " is scrolled toward a far target, "
        "and the state is found again from the blinks after each time.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , SEARCH_ADVANCES(
        "<b>Search this many advances ahead for a target:</b><br>"
        "With only the player and one " + STRING_POKEMON + " blinking, about 67 advances pass each minute "
        "without scrolling the " + STRING_POKEDEX + ".",
        LockMode::UNLOCK_WHILE_RUNNING,
        1000000, 100, 100000000
    )
    , COLLECTION_DISPLAY(true)
    , MAX_RESETS(
        "<b>Maximum resets:</b><br>"
        "Set this to zero to keep going until a target is caught.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 1000
    )
    , KEEP_GOING_AFTER_HIT(
        "<b>Keep going after a hit:</b> (developer mode)<br>"
        "Reset and try again after hitting the target, to collect data over many attempts. "
        "A shiny is left uncaught and lost on the reset.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , TAKE_VIDEO(
        "<b>Take Video:</b><br>"
        "Record a video when the shiny is found.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT(
        "Static Target Hit",
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATION_SHINY(
        "Shiny found",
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
    , m_chase(COLLECTION_DISPLAY, STATE_DISPLAY)
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(POKEMON);
    PA_ADD_OPTION(LEAD);
    PA_ADD_OPTION(SYNCHRONIZE_NATURE);
    PA_ADD_OPTION(FILTERS);
    PA_ADD_OPTION(EYE_BOX);
    PA_ADD_OPTION(DRAW_EYE_BOX);
    PA_ADD_OPTION(USE_EYE_BOX);
    PA_ADD_OPTION(BALL_SELECT);
    PA_ADD_OPTION(ADVANCES_CORRECTION);
    PA_ADD_OPTION(AUTO_CORRECT);
    PA_ADD_OPTION(DEX_SCROLLING);
    PA_ADD_OPTION(SEARCH_ADVANCES);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);
    PA_ADD_OPTION(MAX_RESETS);
    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_OPTION(KEEP_GOING_AFTER_HIT);
    }
    PA_ADD_OPTION(TAKE_VIDEO);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);

    LEAD.add_listener(*this);
    StaticRng::on_config_value_changed(this);
}


void StaticRng::on_config_value_changed(void*){
    SYNCHRONIZE_NATURE.set_visibility(
        LEAD == BdspStaticLead::Synchronize ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );
}


uint8_t StaticRng::synchronize_nature() const{
    return LEAD == BdspStaticLead::Synchronize
        ? (uint8_t)SYNCHRONIZE_NATURE.current_value()
        : BDSP_NO_SYNCHRONIZE;
}

TargetChaseConfig StaticRng::outside_chase_config() const{
    TargetChaseConfig config;
    config.humanoids = 0;       //  found from the blinks
    config.dex_scrolling = false;
    return config;
}

TargetChaseConfig StaticRng::inside_chase_config() const{
    TargetChaseConfig config;
    config.humanoids = m_static_scene->humanoids;
    //  From leaving the blinks to the Pokemon being made, with a second to plan the press.
    config.lead_seconds = INTERACT_AHEAD_SECONDS + 1 + m_static_scene->battle_gap_seconds;
    //  One limit for both: without scrolling, the wait it takes to get that far.
    config.max_wait_seconds = (double)(uint32_t)SEARCH_ADVANCES / inside_model().advances_per_second();
    config.dex_scrolling = DEX_SCROLLING;
    config.dex_search_advances = SEARCH_ADVANCES;
    return config;
}

BlinkRecoveryConfig StaticRng::inside_blink_config() const{
    BlinkRecoveryConfig config;
    config.humanoids = m_static_scene->humanoids;
    config.slots = {0};
    config.tick_seconds = GameSettings::instance().BLINK_TICK_SECONDS;
    config.press_delay_seconds = GameSettings::instance().press_delay_seconds();
    return config;
}

PokemonBlinkSceneModel StaticRng::inside_model() const{
    PokemonBlinkSceneModel model;
    model.humanoids = m_static_scene->humanoids;
    model.pokemon = m_static_scene->pokemon;
    model.tick_seconds = GameSettings::instance().BLINK_TICK_SECONDS;
    return model;
}

uint64_t StaticRng::start_advances() const{
    return (uint64_t)std::max<int64_t>(0, (int64_t)m_static_scene->start_advances + m_correction.value());
}

struct StaticRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspStaticTemplate pokemon;
    BdspRngFilterSnapshot filters;
    TargetSearch search;

    //  The state advances are counted from:
    //  the one found outside, then the one after the last Pokedex trip inside.
    Xorshift128State base_state;
    uint64_t leave_advance = 0;
    WallClock left_at{};

    uint64_t target = 0;
    BdspPokemonResult target_result;
    //  The rolls taken when the Pokemon is made, for it to be made on the target.
    uint64_t rolls_wanted = 0;

    bool have_press = false;
    PokemonSceneMoment moment;      //  when the Pokemon should be made
    WallClock press_time{};
    bool interacted = false;            //  the menu is closed and the Pokemon's dialogue box is up
    bool interact_times_logged = false; //  the odds by interaction time were logged for this target

    std::string failure;
};


bool StaticRng::find_state_outside(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.reset_attempt();
    if (!m_chase.watch_player_eye(env, context, EYE_BOX, DRAW_EYE_BOX, USE_EYE_BOX)
        || !m_chase.solve_state(env, context, outside_chase_config())
    ){
        attempt.failure = m_chase.failure();
        return false;
    }
    return true;
}


bool StaticRng::walk_in(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    const BlinkRecovery& recovery = m_chase.recovery();
    attempt.base_state = recovery.state;
    attempt.left_at = current_time();
    attempt.leave_advance = recovery.clock.advance_at(attempt.left_at);
    env.log("Leaving the blinks outside at advance " + std::to_string(attempt.leave_advance) + ".", COLOR_BLUE);
    m_chase.stop_watching();

    //  The dialogue box takes two B presses to close. The first was made when it opened.
    pbf_press_button(context, BUTTON_B, 80ms, 700ms);
    context.wait_for_all_requests();

    if (!walk_until_black(env, context, {0, +1}, "the cave entrance")){
        attempt.failure = "the screen never went black at the cave entrance";
        return false;
    }
    WallClock black_time = current_time();
    double black_seconds = wait_until_shown(env, context, black_time, "the cave entrance");
    if (black_seconds < 0){
        attempt.failure = "the screen stayed black at the cave entrance";
        return false;
    }
    env.log("The cave showed " + tostr_default(black_seconds) + "s after the screen went black.");

    for (const StaticSceneStep& step : m_static_scene->walk_to_pokemon){
        pbf_press_dpad(context, step.direction, step.hold, step.release);
    }
    context.wait_for_all_requests();
    return true;
}


bool StaticRng::find_state_inside(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!m_chase.watch_player_eye(
        env, context, m_static_scene->beside_eye_box, nullptr, m_static_scene->eye_steadiness
    )){
        attempt.failure = m_chase.failure();
        return false;
    }

    //  The walk in takes a few hundred advances at most.
    uint64_t search_min = attempt.leave_advance;
    if (!m_chase.place_scene(
        env, context, inside_blink_config(), inside_model(), attempt.base_state,
        search_min, search_min + 5000
    )){
        attempt.failure = m_chase.failure();
        return false;
    }

    //  How far the walk in moved the state.
    const PokemonSceneRecovery& scene = m_chase.scene();
    uint64_t first = scene.guesses[0].first_advance;
    env.log("Next to the " + STRING_POKEMON + ", tick 0 is advance " + std::to_string(first) + ": "
        + std::to_string(first - attempt.leave_advance) + " advances after leaving the blinks outside, "
        + tostr_default(seconds_between(attempt.left_at, scene.tick_zero)) + "s later. "
        + std::to_string(scene.guesses.size()) + " way(s) the " + STRING_POKEMON + "'s blinks could go.",
        COLOR_BLUE);
    return true;
}


bool StaticRng::choose_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    //  The Pokemon is made "delay" advances after the rolls aimed at.
    uint64_t delay = start_advances();
    if (!m_chase.reach_scene_target(
        env, context, inside_chase_config(), delay, attempt.search,
        [&](uint64_t target){
            TARGET_DISPLAY.set_target(
                BdspStaticSearcher(m_chase.scene().base_state, attempt.pokemon, 0, synchronize_nature()).generate(target),
                STATE_DISPLAY.from_first_state(target)
            );
        }
    )){
        attempt.failure = m_chase.failure();
        return false;
    }

    //  Pokedex trips may have moved the state advances are counted from.
    attempt.base_state = m_chase.scene().base_state;
    attempt.target = m_chase.target_advance();
    attempt.rolls_wanted = attempt.target - delay;
    attempt.have_press = false;
    attempt.interact_times_logged = false;
    BdspStaticSearcher searcher(attempt.base_state, attempt.pokemon, 0, synchronize_nature());
    attempt.target_result = searcher.generate(attempt.target);
    TARGET_DISPLAY.set_target(attempt.target_result, STATE_DISPLAY.from_first_state(attempt.target));
    env.log("Target advance " + std::to_string(attempt.target) + ": " + attempt.target_result.to_string()
        + ". The " + STRING_POKEMON + " should be made with " + std::to_string(attempt.rolls_wanted)
        + " rolls taken, so the press is about "
        + tostr_default(seconds_between(current_time(), estimate_press_time(attempt))) + "s from now.",
        COLOR_BLUE);
    return true;
}


WallClock StaticRng::estimate_press_time(const Attempt& attempt) const{
    const PokemonSceneRecovery& scene = m_chase.scene();
    //  Before interacting, its rolls are still to come.
    uint64_t oldest = scene.lowest_next_advance()
        + (attempt.interacted ? 0 : (m_static_scene->interact_least_rolls + m_static_scene->interact_most_rolls) / 2);
    double seconds = attempt.rolls_wanted > oldest
        ? (double)(attempt.rolls_wanted - oldest) / scene.model.advances_per_second()
        : 0;
    return scene.tick_time(scene.guesses[0].next_tick) + to_duration(seconds - m_static_scene->battle_gap_seconds);
}


PokemonBlinkSceneModel StaticRng::model_with_interaction(
    const PokemonBlinkSceneModel& model, const Attempt& attempt, WallClock press_time
) const{
    if (attempt.interacted){
        return model;
    }
    return model_with_interaction_at(model, std::max(current_time() + 200ms, press_time - to_duration(INTERACT_AHEAD_SECONDS)));
}

PokemonBlinkSceneModel StaticRng::model_with_interaction_at(const PokemonBlinkSceneModel& model, WallClock interact_time) const{
    PokemonBlinkSceneModel with_interaction = model;
    const PokemonSceneRecovery& scene = m_chase.scene();
    uint64_t tick = std::max(scene.ticks, scene.tick_after(interact_time));
    with_interaction.extra_rolls.push_back({
        tick, m_static_scene->interact_least_rolls, m_static_scene->interact_most_rolls,
        m_static_scene->interact_none_chance
    });
    return with_interaction;
}


double StaticRng::plan_from_seconds(const Attempt& attempt, WallClock now) const{
    double now_seconds = seconds_between(m_chase.scene().tick_zero, now);
    //  Leave about 4 s to close the menu and interact with the Pokemon before the press, or just to press after.
    double from_seconds = now_seconds
        + (attempt.interacted ? PRESS_LEAD_SECONDS : 4) + m_static_scene->battle_gap_seconds;
    //  The press already planned may move a little sooner, since it was planned with that time left.
    if (attempt.have_press){
        from_seconds = std::min(from_seconds, attempt.moment.seconds - 0.5);
    }
    //  But never so soon that the press can't be sent in time.
    return std::max(from_seconds, now_seconds + 0.3 + m_static_scene->battle_gap_seconds);
}

double StaticRng::plan_to_seconds(const Attempt& attempt, double from_seconds) const{
    //  A little past when the Pokemon is expected to be made, in case the estimate is early.
    const PokemonSceneRecovery& scene = m_chase.scene();
    double expected = seconds_between(scene.tick_zero, estimate_press_time(attempt)) + m_static_scene->battle_gap_seconds;
    return std::max(from_seconds, expected) + 20;
}


void StaticRng::log_odds_by_interact_time(
    SingleSwitchProgramEnvironment& env, const Attempt& attempt, double from_seconds
) const{
    const PokemonSceneRecovery& scene = m_chase.scene();
    double to_seconds = plan_to_seconds(attempt, from_seconds);
    WallClock now = current_time();
    WallClock planned = attempt.press_time - to_duration(INTERACT_AHEAD_SECONDS);

    //  Each interaction from a second from now to 20 s before the press, about 2 s apart.
    //  The press is planned again for each, so it may move.
    std::string compared;
    for (double lead = seconds_between(now + 1s, attempt.press_time); lead >= 20; lead -= 2){
        WallClock interact_time = attempt.press_time - to_duration(lead);
        PokemonSceneMoment moment;
        bool cut_short = false;
        bool ok = pick_pokemon_scene_moment(
            scene.base_state, model_with_interaction_at(scene.model, interact_time),
            scene.guesses, attempt.rolls_wanted,
            from_seconds, to_seconds, 0.1, moment, 20000, &cut_short,
            m_static_scene->battle_gap_spread_seconds
        );
        compared += compared.empty() ? "" : ", ";
        compared += tostr_fixed(lead, 0) + "s: ";
        if (!ok){
            compared += "too many";
        }else if (!moment.found || moment.passed){
            compared += "none";
        }else{
            compared += tostr_fixed(100 * moment.odds, 0) + "%";
            double moved = moment.seconds - attempt.moment.seconds;
            if (std::abs(moved) > 0.5){
                compared += " (" + std::string(moved > 0 ? "+" : "") + tostr_fixed(moved, 1) + "s)";
            }
        }
        if (std::abs(seconds_between(planned, interact_time)) < 1){
            compared += " (planned)";
        }
    }
    env.log(
        "Odds by how long before the press the interaction comes (" + compared + "). "
        "The interaction is still made " + tostr_fixed(INTERACT_AHEAD_SECONDS, 0) + "s before.",
        COLOR_BLUE
    );
}


StaticRng::PressPlan StaticRng::plan_press(
    SingleSwitchProgramEnvironment& env, Attempt& attempt, double from_seconds
){
    const PokemonSceneRecovery& scene = m_chase.scene();

    double to_seconds = plan_to_seconds(attempt, from_seconds);

    //  Before interacting, its rolls are counted at the interaction planned for this press.
    //  The interaction moves with the press, so plan again until it stays on the same tick.
    WallClock press_guess = attempt.have_press ? attempt.press_time : estimate_press_time(attempt);
    PokemonSceneMoment moment;
    for (size_t tries = 0; tries < 3; tries++){
        bool cut_short = false;
        if (!pick_pokemon_scene_moment(
            scene.base_state, model_with_interaction(scene.model, attempt, press_guess),
            scene.guesses, attempt.rolls_wanted,
            from_seconds, to_seconds, 0.1, moment, 20000, &cut_short,
            m_static_scene->battle_gap_spread_seconds
        )){
            return PressPlan::TooManyGuesses;
        }
        if (attempt.interacted || !moment.found || moment.passed){
            break;
        }
        WallClock press = scene.tick_zero + to_duration(moment.seconds - m_static_scene->battle_gap_seconds);
        if (std::abs(seconds_between(press_guess, press)) < scene.model.tick_seconds / 2){
            break;
        }
        press_guess = press;
    }
    if (moment.passed){
        return PressPlan::Passed;
    }
    if (!moment.found){
        return PressPlan::NotYet;
    }

    bool changed = !attempt.have_press
        || std::abs(moment.seconds - attempt.moment.seconds) > 0.05
        || std::abs(moment.odds - attempt.moment.odds) > 0.005
        || moment.guesses != attempt.moment.guesses;
    attempt.have_press = true;
    attempt.moment = moment;
    attempt.press_time = scene.tick_zero + to_duration(moment.seconds - m_static_scene->battle_gap_seconds);
    if (changed){
        env.log("Pressing in " + tostr_default(seconds_between(current_time(), attempt.press_time))
            + "s, for the " + STRING_POKEMON + " to be made " + tostr_fixed(moment.seconds, 2)
            + "s after tick 0: " + odds_text(moment) + " that " + std::to_string(attempt.rolls_wanted)
            + " rolls are taken then, with " + tostr_fixed(moment.slack_seconds, 2) + "s to spare either way. "
            + std::to_string(scene.guesses.size()) + " way(s) the " + STRING_POKEMON + "'s blinks could have gone so far.",
            moment.agreeing == moment.guesses ? COLOR_BLUE : COLOR_ORANGE);
    }
    return PressPlan::Ready;
}


bool StaticRng::aim_inside(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    attempt.search = static_target_search(attempt.pokemon, attempt.filters, context, synchronize_nature());
    if (!choose_target(env, context, attempt)){
        return false;
    }

    //  Give up on the target and pick a later one, instead of abandoning the attempt.
    //  After a few in a row, something else is wrong.
    size_t target_tries = 1;
    auto pick_another = [&](const std::string& why) -> bool{
        //  With the Pokemon's dialogue box up, the Pokedex can't be used to reach another target.
        if (attempt.interacted){
            attempt.failure = why + ", after interacting with the " + STRING_POKEMON;
            return false;
        }
        if (target_tries >= 5){
            attempt.failure = why + ", for " + std::to_string(target_tries) + " targets in a row";
            return false;
        }
        target_tries++;
        env.log("Target advance " + std::to_string(attempt.target) + ": " + why + ". Picking another.", COLOR_ORANGE);
        m_chase.skip_scene_target();
        return choose_target(env, context, attempt);
    };

    while (true){
        WallClock now = current_time();
        //  Plan again every 15 s, as the guesses narrow.
        WallClock until = now + 15s;
        WallClock expected = estimate_press_time(attempt);

        if (attempt.have_press || expected - now <= to_duration(PLAN_AHEAD_SECONDS)){
            double from_seconds = plan_from_seconds(attempt, now);
            switch (plan_press(env, attempt, from_seconds)){
            case PressPlan::Ready:{
                if (!attempt.interacted && !attempt.interact_times_logged){
                    attempt.interact_times_logged = true;
                    log_odds_by_interact_time(env, attempt, from_seconds);
                }
                if (!attempt.interacted){
                    WallClock interact_time = attempt.press_time - to_duration(INTERACT_AHEAD_SECONDS);
                    if (interact_time <= now + 200ms){
                        if (!interact_with_pokemon(env, context, attempt)){
                            return false;
                        }
                        continue;
                    }
                    until = std::min(until, interact_time);
                    break;
                }
                WallClock leave = attempt.press_time - to_duration(PRESS_LEAD_SECONDS);
                if (leave <= now + 200ms){
                    return true;
                }
                until = std::min(until, leave);
                break;
            }
            case PressPlan::NotYet:
                if (expected < now - 30s){
                    if (!pick_another("its press could not be planned in time")){
                        return false;
                    }
                    continue;
                }
                attempt.have_press = false;
                break;
            case PressPlan::Passed:
                if (!pick_another("its moment passed before the press could be made")){
                    return false;
                }
                continue;
            case PressPlan::TooManyGuesses:
                //  Far ahead, the guesses can split too much. Wait for them to narrow.
                if (expected - now > to_duration(PLAN_AHEAD_SECONDS)){
                    attempt.have_press = false;
                    break;
                }
                attempt.failure = "there are too many ways the " + STRING_POKEMON + "'s blinks could go to plan a press";
                return false;
            }
        }else{
            until = std::min(until, expected - to_duration(PLAN_AHEAD_SECONDS));
        }

        if (!m_chase.follow_scene(env, context, until)){
            attempt.failure = m_chase.failure();
            return false;
        }
    }
}


bool StaticRng::interact_with_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    //  Interact after the next tick, so its blink is seen first.
    uint64_t tick = m_chase.scene().tick_after(current_time() + 200ms);
    if (!m_chase.static_interact(
        env, context, tick,
        m_static_scene->interacting_eye_box, m_static_scene->interacting_search_box,
        m_static_scene->interact_least_rolls, m_static_scene->interact_most_rolls, m_static_scene->interact_none_chance
    )){
        attempt.failure = m_chase.failure();
        return false;
    }
    attempt.interacted = true;
    //  Plan the press again, with the interaction at the tick it was actually made.
    attempt.have_press = false;
    return true;
}


bool StaticRng::start_battle(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.save_scene_record(env, "aimed");
    m_chase.stop_watching();

    //  The Pokemon's dialogue box has been up since interacting with it.
    ShortDialogDetector dialog;
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame || !dialog.detect(frame)){
        env.log("The " + STRING_POKEMON + "'s dialogue box was not seen. Pressing on time anyway.", COLOR_ORANGE);
    }

    if (!wait_until_moment(context, env.logger(), attempt.press_time)){
        attempt.failure = "the moment to start the battle passed before the press";
        return false;
    }
    WallClock released = press_timed_a(context);
    env.log("Started the battle, for the " + STRING_POKEMON + " to be made with "
        + std::to_string(attempt.rolls_wanted) + " rolls taken ("
        + odds_text(attempt.moment) + "). The press was aimed "
        + tostr_fixed(seconds_between(m_chase.scene().tick_zero, attempt.press_time), 3)
        + "s after tick 0, and finished "
        + tostr_fixed(seconds_between(attempt.press_time, released), 3) + "s after that.",
        COLOR_BLUE);
    return true;
}


BdspAttemptOutcome StaticRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    StaticRng_Descriptor::Stats& stats = env.current_stats<StaticRng_Descriptor::Stats>();

    BattleShinyCheck shiny = check_battle_shiny(
        env, context, true, 60s, true,
        NOTIFICATION_ERROR_RECOVERABLE, NOTIFICATION_SHINY, "Shiny " + STRING_POKEMON,
        STATE_DISPLAY.notification_fields(attempt.target, attempt.target_result.to_string()),
        TAKE_VIDEO
    );
    if (shiny.shiny){
        //  Leave the shiny for the user to catch.
        stats.shinies++;
        if (attempt.target_result.shiny != BdspShiny::None){
            stats.hits++;
        }
        env.log(
            "The " + STRING_POKEMON + " is shiny. "
            + (keep_going_after_hit() ? "Keeping going without catching it." : "Stopping without catching it."),
            COLOR_BLUE
        );
        return BdspAttemptOutcome::Hit;
    }

    BdspObservedPokemon observed;
    if (!catch_and_read(env, context, LANGUAGE, BALL_SELECT.slug(), shiny.known, observed)){
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }
    observed.base_stats = bdsp_rng_stats().get_nothrow(attempt.pokemon.species)->base_stats;
    observed.level = attempt.pokemon.level;

    BdspHitIdentification hit = identify_hit_advance(
        attempt.base_state, attempt.pokemon, attempt.target, 40, observed, synchronize_nature()
    );
    if (hit.success){
        int64_t taken = (int64_t)hit.advance - (int64_t)start_advances();
        env.log("The " + STRING_POKEMON + " was made with " + std::to_string(taken)
            + " rolls taken (aimed at " + std::to_string(attempt.rolls_wanted) + ").",
            COLOR_BLUE);
        record_landing(
            env.logger(), m_correction, TARGET_DISPLAY, attempt.target, hit,
            m_static_scene->humanoids, true, AUTO_CORRECT
        );
    }
    return judge_landing(
        env, NOTIFICATION_HIT, "Static Target Hit", STATE_DISPLAY,
        stats.hits, stats.missed,
        hit, observed, attempt.target, attempt.target_result,
        [&](uint64_t advance, BdspPokemonResult& landed){
            BdspStaticSearcher searcher(attempt.base_state, attempt.pokemon, 0, synchronize_nature());
            landed = searcher.generate(advance);
            return bdsp_filter_wants(attempt.filters, landed);
        }
    );
}


bool StaticRng::keep_going_after_hit() const{
    return STATIC_GLOBALS.DEVELOPER_MODE && KEEP_GOING_AFTER_HIT;
}


BdspAttemptOutcome StaticRng::run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    Attempt attempt(FILTERS.make_snapshot());
    attempt.pokemon = bdsp_rng_target_info(POKEMON).pokemon;

    if (!find_state_outside(env, context, attempt)
        || !walk_in(env, context, attempt)
        || !find_state_inside(env, context, attempt)
    ){
        m_chase.stop_watching();
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    if (!aim_inside(env, context, attempt)){
        //  Keep the blinks next to the Pokemon, to use as test data.
        m_chase.save_scene_record(env, "abandoned");
        m_chase.stop_watching();
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    if (!start_battle(env, context, attempt)){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void StaticRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StaticRng_Descriptor::Stats& stats = env.current_stats<StaticRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    m_chase.reset_run();
    m_static_scene = static_scene(bdsp_rng_target_info(POKEMON).slug);
    if (m_static_scene == nullptr){
        throw InternalProgramError(&env.logger(), PA_CURRENT_FUNCTION, "No scene is set up for this target.");
    }
    m_correction.reset(ADVANCES_CORRECTION);
    TARGET_DISPLAY.set_correction(m_correction.value());

    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    loop.chase = &m_chase;
    bool hit = run_reset_loop(
        env, context, loop, stats.resets, stats.errors,
        [&]{
            BdspAttemptOutcome outcome = run_attempt(env, context);
            m_chase.stop_watching();
            if (outcome == BdspAttemptOutcome::Hit && keep_going_after_hit()){
                env.log("Hit. Keeping going to collect more attempts.", COLOR_BLUE);
                return BdspAttemptOutcome::Missed;
            }
            return outcome;
        }
    );
    m_chase.stop_watching();

    env.update_stats();
    if (!hit){
        send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH, "Reached the reset limit.");
    }
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}


}
}
}
