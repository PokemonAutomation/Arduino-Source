/*  BDSP Fossil RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Notification.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP_FossilRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  the player's eye box
const ImageFloatBox MUSEUM_EYE_BOX(0.4766, 0.4630, 0.0260, 0.0490);

//  eye box for woman in the orange cap behind the counter
static BdspEyeTemplate museum_npc_eye(){
    ImageFloatBox box(0.3104, 0.3269, 0.0219, 0.0417);
    return BdspEyeTemplate{"NPC", box, box, 1};
}

FossilRng_Descriptor::FossilRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:FossilRng",
        STRING_POKEMON + " BDSP", "Fossil RNG",
        "",
        "Fossil RNG manipulation at the Oreburgh Mining Museum.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct FossilRng_Descriptor::Stats : public StatsTracker{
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
std::unique_ptr<StatsTracker> FossilRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


FossilRng::FossilRng()
    : FOSSIL(
        "<b>Fossil " + STRING_POKEMON + ":</b>",
        std::vector<std::string>{
            "omanyte", "kabuto", "aerodactyl", "lileep", "anorith", "cranidos", "shieldon",
        },
        "cranidos"
    )
    , ADVANCES_CORRECTION(-7, 60)
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT("Fossil Target Hit")
    , NOTIFICATION_SHINY("Shiny Fossil")
    , NOTIFICATIONS({
        &NOTIFICATION_HIT,
        &NOTIFICATION_SHINY,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_RECOVERABLE,
        &NOTIFICATION_ERROR_FATAL,
    })
    , m_advancer(COLLECTION_DISPLAY, STATE_DISPLAY)
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(FOSSIL);
    PA_ADD_OPTION(FILTERS);
    PA_ADD_OPTION(ADVANCES_CORRECTION);
    PA_ADD_OPTION(AUTO_CORRECT);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);
    PA_ADD_OPTION(MAX_RESETS);
    PA_ADD_OPTION(DEX_SEARCH_ADVANCES);
    PA_ADD_OPTION(TAKE_VIDEO);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);
}


BdspStaticTemplate FossilRng::selected_fossil() const{
    const std::string& species = FOSSIL.slug();
    BdspStaticTemplate tmpl;
    tmpl.species = species;
    tmpl.level = 1;
    tmpl.guaranteed_ivs = 3;
    tmpl.ability_kind = 3;      //  either regular ability
    tmpl.gender_ratio = (uint8_t)bdsp_species_stats(species).gender_threshold;
    return tmpl;
}

TargetAdvancerConfig FossilRng::advancer_config() const{
    TargetAdvancerConfig config;
    //  Six characters blink at the museum, the player included.
    config.humanoids = 6;
    config.lead_seconds = 10;
    config.dex_scrolling = true;
    config.max_target_advances = DEX_SEARCH_ADVANCES;
    return config;
}

uint64_t FossilRng::accept_advances() const{
    //  The fossil is made 7 advances after the last A press.
    return m_correction.apply(7);
}


struct FossilRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspStaticTemplate fossil;
    BdspRngFilterSnapshot filters;

    BdspPokemonDetails target;

    std::string failure;
};


bool FossilRng::find_state(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    pbf_press_dpad(context, DPAD_UP, 40ms, 460ms);
    pbf_press_dpad(context, DPAD_DOWN, 40ms, 460ms);
    if (!m_advancer.start_attempt(env, context, MUSEUM_EYE_BOX, advancer_config())){
        attempt.failure = m_advancer.failure();
        return false;
    }
    return true;
}


bool FossilRng::reach_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    auto describe_target = [&](uint64_t target_advance){
        BdspStaticSearcher searcher(m_advancer.recovery().state, attempt.fossil, 0);
        attempt.target = BdspPokemonDetails(attempt.fossil.species, searcher.generate(target_advance));
        return attempt.target;
    };

    if (!reach_and_hold(
        env, context, m_advancer, advancer_config(), accept_advances(),
        static_target_search(attempt.fossil, attempt.filters, context),
        TARGET_DISPLAY, STATE_DISPLAY, "Target", describe_target,
        "Accepting the fossil"
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }
    return true;
}


bool FossilRng::accept_fossil(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_advancer.stop_watching();

    pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    pbf_press_dpad(context, DPAD_UP, 40ms, 300ms);
    for (size_t c = 0; c < 4; c++){
        pbf_press_button(context, BUTTON_A, 80ms, 1500ms);
    }
    context.wait_for_all_requests();

    if (!press_on_time(env, context, m_advancer, "Fossil accepted")){
        attempt.failure = "the talk took past the moment to accept the fossil";
        return false;
    }
    return true;
}


BdspAttemptOutcome FossilRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    FossilRng_Descriptor::Stats& stats = env.current_stats<FossilRng_Descriptor::Stats>();
    uint64_t target_advance = m_advancer.target_advance();

    pbf_mash_button(context, BUTTON_B, 10s);
    context.wait_for_all_requests();

    BdspObservedPokemon observed;
    if (!navigate_to_party_summary(env, context, 0)){
        env.log_warning("Could not reach the new " + STRING_POKEMON + "'s summary.");
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }
    bool shiny = false;
    VideoSnapshot page;
    bool shiny_known = read_summary_shiny(env, context, shiny, &page);
    if (record_shiny(env.logger(), shiny_known && shiny, attempt.target.pokemon, stats.shinies, stats.hits)){
        send_shiny_notification(
            env, NOTIFICATION_SHINY, "Shiny Fossil",
            STATE_DISPLAY.notification_fields(target_advance), attempt.target,
            page ? (ImageViewRGB32)page : ImageViewRGB32()
        );
        if (TAKE_VIDEO){
            pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 5000ms);
            context.wait_for_all_requests();
        }
        return BdspAttemptOutcome::Hit;
    }
    read_open_summary(env, context, LANGUAGE, shiny, shiny_known, observed);
    if (!anything_read(observed)){
        env.log_warning("Could not read the new " + STRING_POKEMON + "'s summary.");
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }

    StaticAttempt result;
    result.base_state = m_advancer.recovery().state;
    result.pokemon = attempt.fossil;
    result.target_advance = target_advance;
    result.target = attempt.target;
    result.radius = 20 + 4 * (uint64_t)m_advancer.humanoids();
    result.humanoids = m_advancer.humanoids();
    result.clock_trusted = m_advancer.clock_trusted();
    return judge_static_attempt(
        env, NOTIFICATION_HIT, "Fossil Target Hit", STATE_DISPLAY,
        stats.hits, stats.missed, m_correction, ADVANCES_CORRECTION, AUTO_CORRECT,
        attempt.filters, result, observed
    );
}


BdspAttemptOutcome FossilRng::run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    reset_displays(COLLECTION_DISPLAY, STATE_DISPLAY, TARGET_DISPLAY);

    Attempt attempt(FILTERS.make_snapshot());
    attempt.fossil = selected_fossil();

    if (!find_state(env, context, attempt)
        || !reach_target(env, context, attempt)
        || !accept_fossil(env, context, attempt)
    ){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void FossilRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    FossilRng_Descriptor::Stats& stats = env.current_stats<FossilRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    m_advancer.reset_run();
    m_advancer.set_other_eyes({museum_npc_eye()});
    m_correction.reset(ADVANCES_CORRECTION);

    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    loop.advancer = &m_advancer;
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
