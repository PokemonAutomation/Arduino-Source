/*  BDSP Fishing RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <set>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP_FishingRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  The location where Feebas can be fished, on a few tiles that change each day.
static const char* const FEEBAS_LOCATION = "mt_coronet_upper_b1f";

//  The most time from using the rod to reeling in.
//  A rare target usually ends up near this,
//  which leaves time to cast again a few times if nothing bites.
const double MAX_REEL_SECONDS = 600;

FishingRng_Descriptor::FishingRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:FishingRng",
        STRING_POKEMON + " BDSP", "Fishing RNG",
        "",
        "Fishing RNG manipulation using the player's blinks.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct FishingRng_Descriptor::Stats : public StatsTracker{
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
std::unique_ptr<StatsTracker> FishingRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


FishingRng::FishingRng()
    : LANGUAGE(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , GAME_VERSION(
        "<b>Game:</b>",
        BdspGameVersion_Database(),
        LockMode::LOCK_WHILE_RUNNING,
        BdspGameVersion::BrilliantDiamond
    )
    , LOCATIONS_DATABASE(make_fishing_locations_database())
    , LOCATION(
        "<b>Location:</b><br>"
        "There must be no other characters here, since only the player's blinks can be "
        "watched while reeling in.",
        LOCATIONS_DATABASE,
        LockMode::LOCK_WHILE_RUNNING,
        FEEBAS_LOCATION
    )
    , ROD(
        "<b>Rod:</b>",
        {
            {BdspFishingRod::OldRod,   "old-rod",   "Old Rod"},
            {BdspFishingRod::GoodRod,  "good-rod",  "Good Rod"},
            {BdspFishingRod::SuperRod, "super-rod", "Super Rod"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspFishingRod::SuperRod
    )
    , FEEBAS_TILE(
        "<b>Fishing on a Feebas tile:</b><br>"
        "Feebas can take the place of any " + STRING_POKEMON + " here.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , ROD_DIRECTION(
        "<b>Rod in the registered item wheel:</b><br>"
        "Where the rod is in the wheel that Plus opens. The up slot must be empty.",
        ShortcutDirection_NotUp(),
        LockMode::LOCK_WHILE_RUNNING,
        ShortcutDirection::RIGHT
    )
    , LEAD(
        "<b>Lead " + STRING_POKEMON + "'s ability:</b><br>"
        "With No Guard, something always bites. Without it, the program only uses the rod when "
        "something will bite.",
        {
            {BdspFishingLead::None,         "none",         "None of these"},
            {BdspFishingLead::Synchronize,  "synchronize",  "Synchronize"},
            {BdspFishingLead::NoGuard,      "no-guard",     "No Guard"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspFishingLead::None
    )
    , SYNCHRONIZE_NATURE(
        "<b>Synchronize nature:</b>",
        bdsp_nature_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , SPECIES_DATABASE(make_fishing_species_database(nullptr, false))
    , SPECIES(
        "<b>Target " + STRING_POKEMON + ":</b><br>"
        "Decided when the rod is used.",
        SPECIES_DATABASE,
        LockMode::LOCK_WHILE_RUNNING,
        BDSP_SPECIES_ANY
    )
    , FILTERS(
        "<b>Stop Conditions:</b><br>"
        "Decided when the " + STRING_POKEMON + " is reeled in. If it matches any one of these "
        "filters, the program will stop.<br>",
        StatsHuntMiscFeatureFlags{
            /*action*/ false, /*shiny*/ true, /*gender*/ true, /*nature*/ true
        }
    )
    , EYE_BOX(
        "Eye Box",
        LockMode::LOCK_WHILE_RUNNING,
        BoxOption::EnableMode::ALWAYS_ENABLED,
        false,
        {0.475, 0.440, 0.025, 0.045}
    )
    , DRAW_EYE_BOX(
        "<b>Draw the eye box when the program starts:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , USE_EYE_BOX("Eye Box Ready")
    , BALL_SELECT(
        "<b>Ball to catch with:</b><br>"
        "Used to catch each " + STRING_POKEMON + " that is not shiny, so its stats can be read "
        "to use for calibration. Since the game is reset afterward, this does not use up the ball.",
        LockMode::LOCK_WHILE_RUNNING,
        "poke-ball"
    )
    , COLLECTION_DISPLAY(true)
    , MAX_RESETS(
        "<b>Maximum resets:</b><br>"
        "Set this to zero to keep going until a target is caught.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 1000
    )
    , DEX_SEARCH_ADVANCES(
        "<b>Search this many advances ahead for a target:</b><br>"
        "Far targets are reached by scrolling the " + STRING_POKEDEX + ".",
        LockMode::UNLOCK_WHILE_RUNNING,
        1000000, 1000, 100000000
    )
    , SET_CLOCK(
        "<b>Set the Switch's clock to midnight at each reset:</b><br>"
        "This prevents Feebas tiles from changing.<br>"
        "\"Synchronize Clock via Internet\" must be off in the Switch's settings.",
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
        "Fishing Target Hit",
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
    , m_advancer(COLLECTION_DISPLAY, STATE_DISPLAY)
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(GAME_VERSION);
    PA_ADD_OPTION(LOCATION);
    PA_ADD_OPTION(ROD);
    PA_ADD_OPTION(FEEBAS_TILE);
    PA_ADD_OPTION(ROD_DIRECTION);
    PA_ADD_OPTION(LEAD);
    PA_ADD_OPTION(SYNCHRONIZE_NATURE);
    PA_ADD_OPTION(SPECIES);
    PA_ADD_OPTION(FILTERS);
    PA_ADD_OPTION(EYE_BOX);
    PA_ADD_OPTION(DRAW_EYE_BOX);
    PA_ADD_OPTION(USE_EYE_BOX);
    PA_ADD_OPTION(BALL_SELECT);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);
    PA_ADD_OPTION(MAX_RESETS);
    PA_ADD_OPTION(DEX_SEARCH_ADVANCES);
    PA_ADD_OPTION(SET_CLOCK);
    PA_ADD_OPTION(TAKE_VIDEO);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);

    GAME_VERSION.add_listener(*this);
    LOCATION.add_listener(*this);
    ROD.add_listener(*this);
    FEEBAS_TILE.add_listener(*this);
    LEAD.add_listener(*this);
    FishingRng::on_config_value_changed(this);
}


void FishingRng::on_config_value_changed(void*){
    FEEBAS_TILE.set_visibility(
        LOCATION.slug() == FEEBAS_LOCATION ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );
    SYNCHRONIZE_NATURE.set_visibility(
        LEAD == BdspFishingLead::Synchronize ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );

    //  List only the species this rod can find here.
    const std::vector<EncounterSlot>* slots = find_slots();
    bool feebas = feebas_possible();
    SET_CLOCK.set_visibility(feebas ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN);
    std::lock_guard<std::mutex> lg(m_species_lock);
    if (slots != m_species_slots || feebas != m_species_feebas){
        m_species_slots = slots;
        m_species_feebas = feebas;
        SPECIES.set_database(
            std::make_shared<const StringSelectDatabase>(make_fishing_species_database(slots, feebas)),
            BDSP_SPECIES_ANY
        );
    }
}


const std::vector<EncounterSlot>* FishingRng::find_slots() const{
    return find_encounter_slots(GAME_VERSION, rod_info(ROD).table, LOCATION.slug());
}

bool FishingRng::feebas_possible() const{
    return FEEBAS_TILE && LOCATION.slug() == FEEBAS_LOCATION;
}

double FishingRng::seconds_left_in_day() const{
    if (!SET_CLOCK || !feebas_possible()){
        return -1;
    }
    //  Stop 5 minutes early.
    return m_clock.seconds_left(24, 300);
}

BdspLead FishingRng::selected_lead() const{
    BdspLead lead;
    if (LEAD == BdspFishingLead::Synchronize){
        lead.kind = BdspLeadKind::Synchronize;
        lead.synchronize_nature = (uint8_t)SYNCHRONIZE_NATURE.current_value();
    }
    return lead;
}

BdspWildArea FishingRng::selected_area(Logger& logger) const{
    const std::vector<EncounterSlot>* slots = find_slots();
    if (slots == nullptr){
        throw UserSetupError(logger, "This location has no fishing encounters for this rod.");
    }
    return make_wild_area(rod_info(ROD).type, *slots);
}


TargetAdvancerConfig FishingRng::rod_advancer_config() const{
    TargetAdvancerConfig config;
    config.humanoids = 1;
    //  Closing the dialogue box and opening the item wheel.
    config.lead_seconds = 5;
    config.dex_scrolling = true;
    config.dex_search_advances = DEX_SEARCH_ADVANCES;
    return config;
}

TargetAdvancerConfig FishingRng::reel_advancer_config() const{
    TargetAdvancerConfig config;
    config.humanoids = 1;
    config.lead_seconds = 1;
    config.max_wait_seconds = MAX_REEL_SECONDS;
    config.dex_scrolling = false;
    return config;
}

FishingRng::ReelWindow FishingRng::reel_window() const{
    double advances_per_second = 1 / m_advancer.recovery().clock.tick_seconds;
    //  The reel-in rolls 85 advances after its press, and the rod 2 after its press.
    uint64_t shift = 85 - 2;
    //  At least 180 seconds, enough for the bite and for finding the state again in the dialogue box.
    ReelWindow window;
    window.low = (uint64_t)(180 * advances_per_second) + shift;
    window.high = (uint64_t)(MAX_REEL_SECONDS * advances_per_second) + shift;
    return window;
}


struct FishingRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspWildArea area;
    BdspLead lead;
    bool feebas = false;
    uint8_t bite_rate = 100;
    std::string species;
    //  The species whose gender ratio the reel-in filters use.
    std::string reel_species;
    BdspRngFilterSnapshot filters;

    //  The rod step.
    BdspFishingRoll rod_roll;
    WallClock rod_time;
    bool bite = false;
    BdspPokemonResult planned;      //  the reel-in planned with the rod target

    //  The reel-in step, counted from the state found in the dialogue box.
    Xorshift128State reel_state;
    uint64_t reel_press = 0;
    uint64_t reel_target = 0;
    bool reel_aimed = false;        //  false if it was reeled in at any advance
    BdspPokemonResult reel_result;

    std::string failure;

    std::string rolled_species(const BdspFishingRoll& roll) const{
        return feebas && roll.feebas ? std::string(BDSP_FEEBAS) : area.slots[roll.slot].species;
    }
};


bool FishingRng::reach_rod_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    TargetAdvancerConfig config = rod_advancer_config();

    auto rod_wanted = [&](const BdspFishingRoll& roll){
        return roll.bite < attempt.bite_rate
            && (attempt.species == BDSP_SPECIES_ANY || attempt.species == attempt.rolled_species(roll));
    };
    auto reel_wanted = [&](const BdspPokemonResult& result){
        return bdsp_filter_wants(attempt.filters, result);
    };

    //  Rod advances with a wanted reel-in advance in the window after them.
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        std::vector<uint64_t> ret;
        ReelWindow window = reel_window();
        BdspStaticSearcher reel(
            state, fishing_reel_template(bdsp_rng_stats(), attempt.reel_species), 0,
            attempt.lead.synchronize_nature
        );
        std::vector<BdspRngHit> reel_hits = reel.scan(
            from + window.low, to + window.high, reel_wanted, false, &context
        );
        if (reel_hits.empty()){
            return ret;
        }

        Xorshift128 rng(state);
        rng.advance(from);
        size_t index = 0;
        for (uint64_t advance = from; advance <= to; advance++, rng.next()){
            if ((advance - from) % 65536 == 0){
                context.throw_if_cancelled();
            }
            while (index < reel_hits.size() && reel_hits[index].advances < advance + window.low){
                index++;
            }
            if (index >= reel_hits.size()){
                break;
            }
            if (reel_hits[index].advances > advance + window.high){
                continue;
            }
            if (!rod_wanted(bdsp_roll_fishing_rod(rng, attempt.area.type))){
                continue;
            }
            ret.emplace_back(advance);
            //  Plenty to choose from.
            if (ret.size() >= 100000){
                break;
            }
        }
        return ret;
    };
    auto show_target = [&](uint64_t target_advance){
        const Xorshift128State& state = m_advancer.recovery().state;
        Xorshift128 rng(state);
        rng.advance(target_advance);
        attempt.rod_roll = bdsp_roll_fishing_rod(rng, attempt.area.type);
        std::string species = attempt.rolled_species(attempt.rod_roll);

        ReelWindow window = reel_window();
        BdspStaticSearcher reel(
            state, fishing_reel_template(bdsp_rng_stats(), species), 0,
            attempt.lead.synchronize_nature
        );
        std::vector<BdspRngHit> hits = reel.scan(
            target_advance + window.low, target_advance + window.high, reel_wanted, true
        );
        if (hits.empty()){
            TARGET_DISPLAY.set_note("No reel-in target after this rod target.");
            return;
        }
        attempt.planned = hits[0].result;
        TARGET_DISPLAY.set_target(attempt.planned, STATE_DISPLAY.from_first_state(target_advance));
        env.log("Rod target advance " + std::to_string(target_advance) + ": " + species
            + ". Reel-in target " + std::to_string(hits[0].advances) + ": " + attempt.planned.to_string() + ".",
            COLOR_BLUE);
    };

    //  The rod rolls 2 advances after it is used.
    if (!reach_and_hold(
        env, context, m_advancer, config, 2, search, show_target, nullptr, "Using the rod",
        [this]{ return seconds_left_in_day(); }
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }
    return true;
}


bool FishingRng::use_rod(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_advancer.stop_watching();

    //  Close the dialogue box the blinks were watched in, and open the item wheel.
    if (!open_item_wheel(env, context, attempt.failure)){
        return false;
    }

    attempt.rod_time = m_advancer.press_time();
    if (!press_on_time(env, context, m_advancer, "Rod used", [&]{
        pbf_move_right_joystick(context, shortcut_joystick(ROD_DIRECTION), 80ms, 0ms);
        context.wait_for_all_requests();
        return current_time();
    })){
        attempt.failure = "opening the item wheel took past the moment to use the rod";
        return false;
    }
    return wait_for_cast(env, context, attempt.bite, attempt.failure);
}


bool FishingRng::find_state_after_cast(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!close_overworld_dialog(env.console, context)){
        attempt.failure = "could not close the dialogue box after the cast";
        return false;
    }
    //  Time to put the rod away.
    pbf_wait(context, 1500ms);
    context.wait_for_all_requests();
    if (!m_advancer.find_state_after_press(env, context, 1000)){
        attempt.failure = m_advancer.failure();
        return false;
    }
    return true;
}


bool FishingRng::reach_reel_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!m_advancer.find_state_in_dialog(env, context, 1000)){
        attempt.failure = m_advancer.failure();
        return false;
    }

    BdspStaticTemplate tmpl = fishing_reel_template(
        bdsp_rng_stats(), attempt.rolled_species(attempt.rod_roll)
    );

    bool any_advance = false;
    TargetSearch wanted_search = static_target_search(
        tmpl, attempt.filters, context, attempt.lead.synchronize_nature
    );
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        if (!any_advance){
            return wanted_search(state, from, to);
        }
        std::vector<uint64_t> ret;
        for (uint64_t advance = from; advance <= to && ret.size() < 1000; advance++){
            ret.emplace_back(advance);
        }
        return ret;
    };
    auto show_target = [&](uint64_t target_advance){
        BdspStaticSearcher searcher(m_advancer.recovery().state, tmpl, 0, attempt.lead.synchronize_nature);
        attempt.reel_result = searcher.generate(target_advance);
        TARGET_DISPLAY.set_target(attempt.reel_result, STATE_DISPLAY.from_first_state(target_advance));
    };

    auto describe_target = [&]{
        return "Reel-in target advance " + std::to_string(m_advancer.target_advance()) + ": "
            + attempt.reel_result.to_string()
            + ", height " + std::to_string(attempt.reel_result.height)
            + ", weight " + std::to_string(attempt.reel_result.weight)
            + (any_advance ? " (not a target)" : "") + ".";
    };
    auto seconds_left = [&]{
        double left = MAX_REEL_SECONDS
            - std::chrono::duration<double>(current_time() - attempt.rod_time).count();
        //  Always look at least a little way ahead.
        return std::max(left, 30.0);
    };

    //  The reel-in rolls 85 advances after the press.
    while (!reach_and_hold(
        env, context, m_advancer, reel_advancer_config(), 85, search, show_target, describe_target,
        "Reeling in", seconds_left
    )){
        if (any_advance){
            attempt.failure = "reel-in: " + m_advancer.failure();
            return false;
        }
        //  Reel in anyway, which still shows whether the rod step hit.
        env.log("No reel-in target in reach (" + m_advancer.failure()
            + "). Reeling in at the next advance instead.", COLOR_ORANGE);
        any_advance = true;
    }

    attempt.reel_aimed = !any_advance;
    attempt.reel_state = m_advancer.recovery().state;
    attempt.reel_press = m_advancer.press_advance();
    attempt.reel_target = m_advancer.target_advance();
    return true;
}


bool FishingRng::reel_in(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_advancer.stop_watching();

    if (!press_on_time(env, context, m_advancer, "Reeled in")){
        attempt.failure = "the moment to reel in had already passed";
        return false;
    }
    return true;
}


BdspAttemptOutcome FishingRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    FishingRng_Descriptor::Stats& stats = env.current_stats<FishingRng_Descriptor::Stats>();

    BattleShinyCheck shiny = check_battle_shiny(
        env, context, true, 60s, true,
        NOTIFICATION_ERROR_RECOVERABLE, NOTIFICATION_SHINY, "Shiny Fished " + STRING_POKEMON,
        STATE_DISPLAY.notification_fields(attempt.reel_target, attempt.reel_result.to_string()),
        TAKE_VIDEO
    );
    //  Leave a shiny for the user to catch.
    if (record_shiny(env.logger(), shiny.shiny, attempt.reel_result, stats.shinies, stats.hits)){
        return BdspAttemptOutcome::Hit;
    }

    BdspObservedPokemon observed;
    if (!catch_and_read(env, context, LANGUAGE, BALL_SELECT.slug(), shiny.known, observed)){
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }

    //  Which advance near the reel-in made it.
    uint64_t press = attempt.reel_press;
    std::vector<FishingStatsMatch> matches = find_fishing_matches(
        attempt.reel_state, attempt.area, attempt.feebas, bdsp_rng_stats(),
        press > 10 ? press - 10 : 0, press + 200, observed,
        attempt.lead.synchronize_nature
    );

    //  Sorted by advance. Different levels at the same advance are fine.
    if (matches.empty() || matches.front().advance != matches.back().advance){
        env.log("Could not tell which reel-in advance that was.", COLOR_ORANGE);
        stats.missed++;
        return BdspAttemptOutcome::Missed;
    }
    const FishingStatsMatch& match = matches[0];
    std::string expected = attempt.rolled_species(attempt.rod_roll);
    env.log("Caught " + match.species + " (expected " + expected + "): " + match.pokemon.to_string() + ".",
        COLOR_BLUE);
    log_advance_offset(env.logger(), attempt.reel_target, match.advance);
    bool reel_hit = attempt.reel_aimed && match.advance == attempt.reel_target;
    //  Only the species counts, since the level is not predicted.
    bool rod_hit = match.species == expected;
    if (reel_hit && rod_hit){
        stats.hits++;
        env.log("Both steps hit.", COLOR_BLUE);
    }else{
        stats.missed++;
        env.log(std::string("The rod step ") + (rod_hit ? "hit" : "missed")
            + " and the reel-in step " + (reel_hit ? "hit." : "missed."), COLOR_ORANGE);
    }
    bool species_wanted = attempt.species == BDSP_SPECIES_ANY || attempt.species == match.species;
    if (species_wanted && bdsp_filter_wants(attempt.filters, match.pokemon)){
        env.log("It passes the filter, so this one will do. Stopping.", COLOR_BLUE);
        send_hit_notification(
            env, NOTIFICATION_HIT, "Fishing Target Hit", STATE_DISPLAY, match.advance,
            match.species + " Lv " + std::to_string(match.level) + ", " + match.pokemon.to_string()
                + ", height " + std::to_string(match.pokemon.height)
                + ", weight " + std::to_string(match.pokemon.weight)
        );
        return BdspAttemptOutcome::Hit;
    }
    return BdspAttemptOutcome::Missed;
}


BdspAttemptOutcome FishingRng::run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    Attempt attempt(FILTERS.make_snapshot());
    attempt.area = selected_area(env.logger());
    attempt.lead = selected_lead();
    attempt.feebas = feebas_possible();
    attempt.bite_rate = LEAD == BdspFishingLead::NoGuard ? (uint8_t)100 : rod_info(ROD).bite_rate;
    attempt.species = SPECIES.slug();
    attempt.reel_species = attempt.species != BDSP_SPECIES_ANY
        ? attempt.species
        : attempt.area.slots[0].species;

    if (!m_advancer.start_attempt(env, context, EYE_BOX, DRAW_EYE_BOX, USE_EYE_BOX, rod_advancer_config())){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, m_advancer.failure());
    }
    for (size_t cast = 1;; cast++){
        if (!reach_rod_target(env, context, attempt) || !use_rod(env, context, attempt)){
            return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
        }
        if (attempt.bite){
            break;
        }
        if (cast >= 10){
            return abandon_attempt(env.logger(), TARGET_DISPLAY, "nothing bit in 10 casts");
        }
        env.log("Nothing bit. Finding the state again to cast again.", COLOR_ORANGE);
        if (!find_state_after_cast(env, context, attempt)){
            return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
        }
    }

    if (!hook_bite(env, context, attempt.failure)
        || !reach_reel_target(env, context, attempt)
        || !reel_in(env, context, attempt)
    ){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void FishingRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    FishingRng_Descriptor::Stats& stats = env.current_stats<FishingRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    //  Fail now rather than after the first state recovery.
    BdspWildArea area = selected_area(env.logger());
    if (SPECIES.slug() == BDSP_SPECIES_ANY){
        std::set<uint8_t> ratios;
        for (const BdspWildSlot& slot : area.slots){
            ratios.insert(slot.gender_ratio);
        }
        if (ratios.size() > 1){
            env.log("These " + STRING_POKEMON + " have different gender ratios. Gender filters "
                "use " + area.slots[0].species + "'s.", COLOR_ORANGE);
        }
    }

    m_advancer.reset_run();

    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    loop.advancer = &m_advancer;
    if (SET_CLOCK && feebas_possible()){
        loop.reset_first = true;
        loop.before_reset = [&]{
            m_clock.set(env, context, 0);
        };
    }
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
