/*  BDSP Static RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <atomic>
#include <memory>
#include <optional>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTargets.h"
#include "PokemonBDSP_StaticRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


StaticRng_Descriptor::StaticRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StaticRng",
        STRING_POKEMON + " BDSP", "Static RNG",
        "",
        "RNG manipulation for stationary, single-encounter " + STRING_POKEMON + ".",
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
    : POKEMON(
        "<b>" + STRING_POKEMON + ":</b><br>"
        "Save the game outside the cave or Spear Pillar.",
        std::vector<std::string>{"azelf", "uxie", "dialga", "palkia"},
        "azelf"
    )
    , USE_EYE_BOX("Eye Box Ready")
    , BALL_SELECT("master-ball")
    , ADVANCES_CORRECTION(-100, 60)
    , KEEP_GOING_AFTER_HIT(
        "<b>Keep going after a hit:</b> (developer mode)<br>"
        "Any shiny is lost on the reset.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT("Static Target Hit")
    , NOTIFICATION_SHINY("Shiny found")
    , NOTIFICATIONS({
        &NOTIFICATION_HIT,
        &NOTIFICATION_SHINY,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_RECOVERABLE,
        &NOTIFICATION_ERROR_FATAL,
    })
    , m_aimer(EYE_BOX, DRAW_EYE_BOX, USE_EYE_BOX, COLLECTION_DISPLAY, STATE_DISPLAY, TARGET_DISPLAY)
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(POKEMON);
    PA_ADD_OPTION(LEAD_SYNCHRONIZE);
    PA_ADD_OPTION(SYNCHRONIZE_NATURE);
    PA_ADD_OPTION(FILTERS);
    PA_ADD_OPTION(DRAW_EYE_BOX);
    PA_ADD_OPTION(USE_EYE_BOX);
    PA_ADD_OPTION(EYE_BOX);
    PA_ADD_OPTION(BALL_SELECT);
    PA_ADD_OPTION(ADVANCES_CORRECTION);
    PA_ADD_OPTION(AUTO_CORRECT);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);
    PA_ADD_OPTION(MAX_RESETS);
    PA_ADD_OPTION(DEX_SEARCH_ADVANCES);
    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_OPTION(KEEP_GOING_AFTER_HIT);
    }
    PA_ADD_OPTION(TAKE_VIDEO);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);

    LEAD_SYNCHRONIZE.add_listener(*this);
    StaticRng::on_config_value_changed(this);
}


void StaticRng::on_config_value_changed(void*){
    SYNCHRONIZE_NATURE.set_visibility(
        LEAD_SYNCHRONIZE ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );
}


uint8_t StaticRng::synchronize_nature() const{
    return SYNCHRONIZE_NATURE.lead(LEAD_SYNCHRONIZE).synchronize_nature;
}

BdspAttemptOutcome StaticRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, StaticEncounterAimer::Attempt& attempt
){
    StaticRng_Descriptor::Stats& stats = env.current_stats<StaticRng_Descriptor::Stats>();

    BdspObservedPokemon observed;
    std::optional<BdspAttemptOutcome> ended = check_wild_battle(
        env, context, LANGUAGE, BALL_SELECT.slug(),
        NOTIFICATION_ERROR_RECOVERABLE, NOTIFICATION_SHINY, "Shiny " + STRING_POKEMON,
        STATE_DISPLAY, attempt.target, attempt.target_result, TAKE_VIDEO,
        stats.shinies, stats.hits, stats.errors, observed
    );
    if (ended){
        return *ended;
    }

    return judge_static_attempt(
        env, NOTIFICATION_HIT, "Static Target Hit", STATE_DISPLAY,
        stats.hits, stats.missed, m_aimer.correction(), ADVANCES_CORRECTION, AUTO_CORRECT,
        attempt.filters, m_aimer.to_judge(attempt), observed
    );
}


bool StaticRng::keep_going_after_hit() const{
    return STATIC_GLOBALS.DEVELOPER_MODE && KEEP_GOING_AFTER_HIT;
}


BdspAttemptOutcome StaticRng::run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    reset_displays(COLLECTION_DISPLAY, STATE_DISPLAY, TARGET_DISPLAY);

    StaticEncounterAimer::Attempt attempt(FILTERS.make_snapshot());
    attempt.pokemon = bdsp_rng_target_info(POKEMON.slug()).pokemon;

    if (!m_aimer.run(env, context, attempt)){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void StaticRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StaticRng_Descriptor::Stats& stats = env.current_stats<StaticRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    const StaticEncounter* encounter = static_encounter(POKEMON.slug());
    if (encounter == nullptr){
        throw InternalProgramError(&env.logger(), PA_CURRENT_FUNCTION, "No encounter is set up for this target.");
    }
    m_aimer.reset_run(*encounter, synchronize_nature(), DEX_SEARCH_ADVANCES, ADVANCES_CORRECTION);

    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    loop.advancer = &m_aimer.advancer();
    bool hit = run_reset_loop(
        env, context, loop, stats.resets, stats.errors,
        [&]{
            BdspAttemptOutcome outcome = run_attempt(env, context);
            if (outcome == BdspAttemptOutcome::Hit && keep_going_after_hit()){
                env.log_info("Hit. Keeping going to collect more attempts.", COLOR_BLUE);
                return BdspAttemptOutcome::Missed;
            }
            return outcome;
        }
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
