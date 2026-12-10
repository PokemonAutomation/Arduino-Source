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
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_RngStatsDatabase.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngExecution.h"
#include "PokemonBDSP_FossilRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


const uint8_t MUSEUM_HUMANOIDS = 6;

// the player's eye box
const ImageFloatBox MUSEUM_EYE_BOX(0.4766, 0.4630, 0.0260, 0.0490);

// eye box for woman in the orange cap behind the counter
static BdspEyeTemplate museum_npc_eye(){
    ImageFloatBox box(0.3104, 0.3269, 0.0219, 0.0417);
    return BdspEyeTemplate{"NPC", box, box, 1};
}

//  Advances from the last A press to the fossil being made. Measured from two attempts.
const uint8_t DEFAULT_ACCEPT_ADVANCES = 7;

static const RngStatsDatabase& bdsp_rng_stats(){
    static const RngStatsDatabase database("PokemonBDSP/Rng/BaseStats.json");
    return database;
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
        , errors(m_stats["Errors"])
    {
        m_display_order.emplace_back("Resets");
        m_display_order.emplace_back(Stat("Missed", HIDDEN_IF_ZERO));
        m_display_order.emplace_back(Stat("Hit", HIDDEN_IF_ZERO));
        m_display_order.emplace_back(Stat("Errors", HIDDEN_IF_ZERO));
    }
    std::atomic<uint64_t>& resets;
    std::atomic<uint64_t>& missed;
    std::atomic<uint64_t>& hits;
    std::atomic<uint64_t>& errors;
};
std::unique_ptr<StatsTracker> FossilRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


FossilRng::FossilRng()
    : LANGUAGE(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , FOSSIL(
        "<b>Fossil " + STRING_POKEMON + ":</b>",
        std::vector<std::string>{
            "omanyte", "kabuto", "aerodactyl", "lileep", "anorith", "cranidos", "shieldon",
        },
        "cranidos"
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
        "Raise this if attempts keep landing late, and lower it if they land early.",
        LockMode::LOCK_WHILE_RUNNING,
        0, (int8_t)(-(int)DEFAULT_ACCEPT_ADVANCES), 60
    )
    , AUTO_CORRECT(
        "<b>Correct automatically:</b><br>"
        "Change the correction above during the run when several attempts in a row land early or late. "
        "The current value is shown under Target.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , COLLECTION_DISPLAY(true)
    , MAX_RESETS(
        "<b>Maximum resets:</b><br>"
        "Set this to zero to keep going until a target is received.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 1000
    )
    , DEX_SEARCH_ADVANCES(
        "<b>Search this many advances ahead for a target:</b><br>"
        "Far targets are reached by scrolling the " + STRING_POKEDEX + ".",
        LockMode::UNLOCK_WHILE_RUNNING,
        1000000, 1000, 100000000
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT(
        "Fossil Target Received",
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATIONS({
        &NOTIFICATION_HIT,
        &NOTIFICATION_ERROR_RECOVERABLE,
        &NOTIFICATION_ERROR_FATAL,
    })
    , m_chase(COLLECTION_DISPLAY, STATE_DISPLAY)
{
    {
        std::vector<std::unique_ptr<EditableTableRow>> defaults;
        auto row = std::make_unique<BdspRngFilterRow>(FILTERS);
        row->misc.shiny.set(StatsHuntShinyFilter::Shiny);
        defaults.emplace_back(std::move(row));
        FILTERS.set_default(std::move(defaults));
        FILTERS.restore_defaults();
    }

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
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);
}


BdspStaticTemplate FossilRng::selected_fossil(Logger& logger) const{
    const std::string& species = FOSSIL.slug();
    const RngStats* stats = bdsp_rng_stats().get_nothrow(species);
    if (stats == nullptr){
        throw UserSetupError(logger, "No species data for " + species + ".");
    }
    BdspStaticTemplate tmpl;
    tmpl.species = species;
    tmpl.level = 1;
    tmpl.guaranteed_ivs = 3;
    tmpl.ability_kind = 3;      //  either regular ability
    tmpl.gender_ratio = (uint8_t)stats->gender_threshold;
    return tmpl;
}

TargetChaseConfig FossilRng::chase_config() const{
    TargetChaseConfig config;
    config.humanoids = MUSEUM_HUMANOIDS;
    config.lead_seconds = 10;
    config.dex_scrolling = true;
    config.dex_search_advances = DEX_SEARCH_ADVANCES;
    return config;
}

uint64_t FossilRng::accept_advances() const{
    return (uint64_t)std::max<int64_t>(0, (int64_t)DEFAULT_ACCEPT_ADVANCES + m_correction.value());
}


struct FossilRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspStaticTemplate fossil;
    BdspRngFilterSnapshot filters;

    BdspPokemonResult target;

    std::string failure;
};


BdspFossilOutcome FossilRng::abandon(SingleSwitchProgramEnvironment& env, const std::string& reason){
    env.log("Abandoning this attempt: " + reason, COLOR_ORANGE);
    TARGET_DISPLAY.set_note(reason);
    return BdspFossilOutcome::Abandoned;
}


bool FossilRng::find_state(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    pbf_press_dpad(context, DPAD_UP, 40ms, 460ms);
    pbf_press_dpad(context, DPAD_DOWN, 40ms, 460ms);
    m_chase.reset_attempt();
    if (!m_chase.watch_player_eye(env, context, MUSEUM_EYE_BOX, nullptr)
        || !m_chase.solve_state(env, context, chase_config())
    ){
        attempt.failure = m_chase.failure();
        return false;
    }
    return true;
}


bool FossilRng::reach_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    TargetChaseConfig config = chase_config();
    uint64_t span = accept_advances();

    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspStaticSearcher searcher(state, attempt.fossil, 0);
        std::vector<BdspRngHit> hits = searcher.scan(
            from, to,
            [&](const BdspPokemonResult& result){ return bdsp_filter_wants(attempt.filters, result); },
            false, &static_cast<CancellableScope&>(context)
        );
        std::vector<uint64_t> advances;
        for (const BdspRngHit& hit : hits){
            advances.emplace_back(hit.advances);
        }
        return advances;
    };
    auto show_target = [&](uint64_t target_advance){
        BdspStaticSearcher searcher(m_chase.recovery().state, attempt.fossil, 0);
        attempt.target = searcher.generate(target_advance);
        TARGET_DISPLAY.set_target(attempt.target, target_advance);
    };

    do{
        if (!m_chase.reach_target(env, context, config, span, search, nullptr, show_target)){
            attempt.failure = m_chase.failure();
            return false;
        }
        env.log("Target advance " + std::to_string(m_chase.target_advance()) + ": "
            + attempt.target.to_string(), COLOR_BLUE);
        env.log("Accepting the fossil at advance " + std::to_string(m_chase.press_advance())
            + ", in " + tostr_default(m_chase.wait_seconds()) + "s.", COLOR_BLUE);
    }while (!m_chase.hold_for_press(env, context, config));
    return true;
}


bool FossilRng::accept_fossil(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.stop_watching();

    pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    pbf_press_dpad(context, DPAD_UP, 40ms, 300ms);
    for (size_t c = 0; c < 4; c++){
        pbf_press_button(context, BUTTON_A, 80ms, 1500ms);
    }
    context.wait_for_all_requests();

    const AdvanceClock& clock = m_chase.recovery().clock;
    WallClock press_time = m_chase.press_time();
    if (!wait_until_moment(context, env.logger(), press_time)){
        attempt.failure = "the talk took past the moment to accept the fossil";
        return false;
    }
    WallClock released = press_timed_a(context);
    env.log("Fossil accepted at advance " + std::to_string(m_chase.press_advance()) + ".", COLOR_BLUE);
    double finished_after = std::chrono::duration_cast<std::chrono::duration<double>>(
        released - press_time
    ).count();
    env.log("The press was aimed " + tostr_fixed(clock.seconds_since_tick(press_time), 3)
        + "s after a tick (ticks are " + tostr_fixed(clock.tick_seconds, 3)
        + "s, press delay " + tostr_fixed(clock.press_delay_seconds, 3)
        + "s), and finished " + tostr_fixed(finished_after, 3) + "s after that.", COLOR_BLUE);
    return true;
}


BdspFossilOutcome FossilRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    FossilRng_Descriptor::Stats& stats = env.current_stats<FossilRng_Descriptor::Stats>();
    uint64_t target_advance = m_chase.target_advance();

    pbf_mash_button(context, BUTTON_B, 10s);
    context.wait_for_all_requests();

    BdspObservedPokemon observed;
    if (!navigate_to_party_summary(env, context, 0)){
        env.log("Could not reach the new " + STRING_POKEMON + "'s summary.", COLOR_ORANGE);
        stats.errors++;
        return BdspFossilOutcome::Unverifiable;
    }
    bool shiny = false;
    VideoSnapshot page;
    bool shiny_known = read_summary_shiny(env, context, shiny, &page);
    if (shiny_known && shiny){
        m_shiny_screenshot = page;
    }
    read_open_summary(env, context, LANGUAGE, shiny, shiny_known, observed);
    observed.base_stats = bdsp_rng_stats().get_nothrow(attempt.fossil.species)->base_stats;
    observed.level = 1;

    BdspHitIdentification hit = identify_hit_advance(
        m_chase.recovery().state, attempt.fossil, target_advance,
        20 + 4 * (uint64_t)m_chase.humanoids(), observed
    );
    if (!hit.success){
        env.log("Could not tell which advance that was: " + hit.failure_reason, COLOR_ORANGE);
        if (shiny_known && shiny){
            //  Never reset past a shiny.
            env.log("It is shiny, so this one will do. Stopping.", COLOR_BLUE);
            stats.hits++;
            return BdspFossilOutcome::Hit;
        }
        if (consistent_with(attempt.target, observed)){
            env.log("What was read matches the target, so it counts as a hit.", COLOR_BLUE);
            stats.hits++;
            return BdspFossilOutcome::Hit;
        }
        env.log("What was read is not the target, so it counts as a miss.", COLOR_ORANGE);
        stats.missed++;
        return BdspFossilOutcome::Missed;
    }

    log_landing(env.logger(), target_advance, hit.advance);
    if (!m_chase.clock_trusted()){
        env.log("The clock could not be confirmed before the press, so this landing does not "
            "count toward the correction.", COLOR_ORANGE);
    }else if (m_correction.record(env.logger(), hit.offset, m_chase.humanoids(), AUTO_CORRECT)){
        TARGET_DISPLAY.set_correction(m_correction.value());
    }
    if (hit.offset == 0){
        stats.hits++;
        return BdspFossilOutcome::Hit;
    }
    stats.missed++;

    BdspStaticSearcher searcher(m_chase.recovery().state, attempt.fossil, 0);
    if ((shiny_known && shiny) || bdsp_filter_wants(attempt.filters, searcher.generate(hit.advance))){
        env.log("It passes the filter anyway, so this one will do. Stopping.", COLOR_BLUE);
        return BdspFossilOutcome::Hit;
    }
    return BdspFossilOutcome::Missed;
}


BdspFossilOutcome FossilRng::run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    Attempt attempt(FILTERS.make_snapshot());
    attempt.fossil = selected_fossil(env.logger());
    m_shiny_screenshot = VideoSnapshot();

    if (!find_state(env, context, attempt)
        || !reach_target(env, context, attempt)
        || !accept_fossil(env, context, attempt)
    ){
        return abandon(env, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void FossilRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    FossilRng_Descriptor::Stats& stats = env.current_stats<FossilRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    //  Fail now rather than after the first state recovery.
    selected_fossil(env.logger());

    m_chase.reset_run();
    m_chase.set_other_eyes({museum_npc_eye()});
    m_correction.reset(ADVANCES_CORRECTION);
    TARGET_DISPLAY.set_correction(m_correction.value());

    //  The first attempt starts from where the user left the game.
    bool reset = false;
    uint64_t resets = 0;
    while (true){
        if (MAX_RESETS != 0 && resets >= MAX_RESETS){
            env.log("Reached the reset limit.", COLOR_ORANGE);
            break;
        }
        resets++;

        bool started = true;
        if (reset){
            go_home(env.console, context);
            started = reset_game_from_home(
                env, env.console, context,
                ConsoleSettings::instance().TOLERATE_SYSTEM_UPDATE_MENU_FAST
            );
            m_chase.game_reloaded();
        }

        BdspFossilOutcome outcome = BdspFossilOutcome::Abandoned;
        if (started){
            reset = true;
            try{
                outcome = run_attempt(env, context);
            }catch (OperationFailedException& e){
                stats.errors++;
                env.log("Attempt failed: " + e.message(), COLOR_RED);
            }catch (...){
                //  The program is stopping: take the eye boxes off the screen.
                m_chase.stop_watching();
                throw;
            }
            //  The attempt is over, so take the eye boxes off the screen.
            m_chase.stop_watching();
        }

        stats.resets++;
        env.update_stats();

        if (outcome == BdspFossilOutcome::Hit){
            //  With the summary's first page when a shiny was read.
            send_program_notification(
                env, NOTIFICATION_HIT, COLOR_GREEN, "Fossil Target Received",
                {{"Advance", std::to_string(m_chase.target_advance())}},
                "",
                m_shiny_screenshot ? (ImageViewRGB32)m_shiny_screenshot : ImageViewRGB32(),
                true
            );
            break;
        }
    }

    env.update_stats();
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}


}
}
}
