/*  BDSP Fishing RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <set>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_LocationsDatabase.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_ItemWheelDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MarkFinder.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngExecution.h"
#include "PokemonBDSP_FishingRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  The location where Feebas can be fished, on a few tiles that change each day.
static const char* const FEEBAS_LOCATION = "mt_coronet_upper_b1f";
static const char* const FEEBAS = "feebas";

//  The most time from using the rod to reeling in. A rare target usually ends up near
//  this, which leaves time to cast again a few times if nothing bites.
const double MAX_REEL_SECONDS = 600;


static const char* rod_table(BdspFishingRod rod){
    switch (rod){
    case BdspFishingRod::OldRod:    return "oldrod";
    case BdspFishingRod::GoodRod:   return "goodrod";
    case BdspFishingRod::SuperRod:  return "superrod";
    }
    return "oldrod";
}

static BdspEncounterType rod_type(BdspFishingRod rod){
    switch (rod){
    case BdspFishingRod::OldRod:    return BdspEncounterType::OldRod;
    case BdspFishingRod::GoodRod:   return BdspEncounterType::GoodRod;
    case BdspFishingRod::SuperRod:  return BdspEncounterType::SuperRod;
    }
    return BdspEncounterType::OldRod;
}

//  The chance of a bite, out of 100.
static uint8_t bite_rate(BdspFishingRod rod){
    switch (rod){
    case BdspFishingRod::OldRod:    return 25;
    case BdspFishingRod::GoodRod:   return 50;
    case BdspFishingRod::SuperRod:  return 75;
    }
    return 25;
}

//  Only the locations with fishing.
static StringSelectDatabase make_fishing_locations_database(){
    StringSelectDatabase all = make_locations_database("PokemonBDSP/Rng/Locations.json");
    const auto* fishing = bdsp_encounters(BdspGameVersion::BrilliantDiamond).get_nothrow("oldrod");
    StringSelectDatabase database;
    for (const StringSelectEntry& entry : all.case_list()){
        if (fishing != nullptr && fishing->find(entry.slug) != fishing->end()){
            database.add_entry(entry);
        }
    }
    return database;
}

static StringSelectDatabase make_species_database(const std::vector<EncounterSlot>* slots, bool feebas){
    StringSelectDatabase database = make_slot_species_database(slots);
    if (feebas){
        add_species_entry(database, FEEBAS);
    }
    return database;
}

//  Not up, since the programs open an empty up slot to get the box they watch blinks in.
static const EnumDropdownDatabase<ShortcutDirection>& rod_directions(){
    static const EnumDropdownDatabase<ShortcutDirection> database({
        {ShortcutDirection::RIGHT,  "right", "Right"},
        {ShortcutDirection::DOWN,   "down",  "Down"},
        {ShortcutDirection::LEFT,   "left",  "Left"},
    });
    return database;
}



//  What using the rod rolls: the bite, then Feebas, which only counts on a Feebas tile,
//  then the slot.
struct FishingRodRoll{
    uint8_t bite = 0;       //  something bites if this is below the bite rate
    bool feebas = false;
    uint8_t slot = 0;
};

static FishingRodRoll roll_rod(Xorshift128 rng, const BdspWildArea& area){
    FishingRodRoll ret;
    ret.bite = (uint8_t)(rng.next() % 100);
    ret.feebas = rng.next() % 2 == 1;
    ret.slot = bdsp_wild_slot(area.type, rng.next() % 100);
    return ret;
}

//  What reeling in rolls, as a Pokemon with no fixed IVs or ability.
static BdspStaticTemplate reel_template(const std::string& species){
    BdspStaticTemplate tmpl;
    tmpl.species = species;
    tmpl.guaranteed_ivs = 0;
    tmpl.ability_kind = 3;
    const RngStats* stats = bdsp_rng_stats().get_nothrow(species);
    tmpl.gender_ratio = stats != nullptr ? (uint8_t)stats->gender_threshold : 255;
    return tmpl;
}


//  A species that may have been caught, and its possible levels.
struct FishingCandidate{
    std::string species;
    uint8_t min_level = 1;
    uint8_t max_level = 100;
};

//  An advance whose reel-in rolls fit what was read.
struct FishingStatsMatch{
    uint64_t advance = 0;
    std::string species;
    uint8_t level = 1;
    BdspPokemonResult pokemon;
};

static std::vector<FishingCandidate> fishing_candidates(const BdspWildArea& area, bool feebas){
    std::map<std::string, FishingCandidate> by_species;
    for (const BdspWildSlot& slot : area.slots){
        auto iter = by_species.find(slot.species);
        if (iter == by_species.end()){
            by_species[slot.species] = FishingCandidate{slot.species, slot.min_level, slot.max_level};
            continue;
        }
        iter->second.min_level = std::min(iter->second.min_level, slot.min_level);
        iter->second.max_level = std::max(iter->second.max_level, slot.max_level);
    }
    std::vector<FishingCandidate> ret;
    for (auto& item : by_species){
        ret.emplace_back(item.second);
    }
    //  Feebas has its own levels, the same for every rod.
    if (feebas && by_species.find(FEEBAS) == by_species.end()){
        ret.emplace_back(FishingCandidate{FEEBAS, 10, 20});
    }
    return ret;
}

//  The advances from "first" to "last" whose reel-in rolls fit what was read, for any
//  species and level that may have been caught.
static std::vector<FishingStatsMatch> find_stats_matches(
    const Xorshift128State& state, const std::vector<FishingCandidate>& candidates,
    uint64_t first, uint64_t last, const BdspObservedPokemon& observed,
    uint8_t synchronize_nature
){
    std::vector<FishingStatsMatch> ret;
    for (const FishingCandidate& candidate : candidates){
        const RngStats* stats = bdsp_rng_stats().get_nothrow(candidate.species);
        if (stats == nullptr){
            continue;
        }
        for (uint16_t level = candidate.min_level; level <= candidate.max_level; level++){
            BdspObservedPokemon expected = observed;
            expected.base_stats = stats->base_stats;
            expected.level = (uint8_t)level;
            BdspStaticSearcher searcher(state, reel_template(candidate.species), 0, synchronize_nature);
            std::vector<BdspRngHit> hits = searcher.scan(
                first, last,
                [&](const BdspPokemonResult& result){ return consistent_with(result, expected); }
            );
            for (const BdspRngHit& hit : hits){
                ret.emplace_back(FishingStatsMatch{hit.advances, candidate.species, (uint8_t)level, hit.result});
            }
        }
    }
    std::sort(ret.begin(), ret.end(), [](const FishingStatsMatch& a, const FishingStatsMatch& b){
        return a.advance < b.advance;
    });
    return ret;
}

static std::string signed_offset(uint64_t advance, uint64_t from){
    int64_t offset = (int64_t)advance - (int64_t)from;
    return (offset >= 0 ? "+" : "") + std::to_string(offset);
}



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
        rod_directions(),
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
    , SPECIES_DATABASE(make_species_database(nullptr, false))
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
        "Before each reset, set the clock to 0:00 on the same date, to keep the Feebas tiles "
        "from changing. Save the game on the Feebas tile first.<br>"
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
    , m_chase(COLLECTION_DISPLAY, STATE_DISPLAY)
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
            std::make_shared<const StringSelectDatabase>(make_species_database(slots, feebas)),
            BDSP_SPECIES_ANY
        );
    }
}


const std::vector<EncounterSlot>* FishingRng::find_slots() const{
    return find_encounter_slots(GAME_VERSION, rod_table(ROD), LOCATION.slug());
}

bool FishingRng::feebas_possible() const{
    return FEEBAS_TILE && LOCATION.slug() == FEEBAS_LOCATION;
}

double FishingRng::seconds_left_in_day() const{
    if (!SET_CLOCK || !feebas_possible()){
        return -1;
    }
    //  Stop 5 minutes early.
    double left = 24 * 3600 - 300
        - std::chrono::duration<double>(current_time() - m_clock_set_at).count();
    return std::max(left, 0.0);
}

uint8_t FishingRng::synchronize_nature() const{
    return LEAD == BdspFishingLead::Synchronize
        ? (uint8_t)SYNCHRONIZE_NATURE.current_value()
        : BDSP_NO_SYNCHRONIZE;
}

BdspWildArea FishingRng::selected_area(Logger& logger) const{
    const std::vector<EncounterSlot>* slots = find_slots();
    if (slots == nullptr){
        throw UserSetupError(logger, "This location has no fishing encounters for this rod.");
    }
    return make_wild_area(rod_type(ROD), *slots);
}


TargetChaseConfig FishingRng::rod_chase_config() const{
    TargetChaseConfig config;
    config.humanoids = 1;
    //  Closing the dialogue box and opening the item wheel.
    config.lead_seconds = 5;
    config.dex_scrolling = true;
    config.dex_search_advances = DEX_SEARCH_ADVANCES;
    return config;
}

TargetChaseConfig FishingRng::reel_chase_config() const{
    TargetChaseConfig config;
    config.humanoids = 1;
    config.lead_seconds = 1;
    config.max_wait_seconds = MAX_REEL_SECONDS;
    config.dex_scrolling = false;
    return config;
}

void FishingRng::reel_window(int64_t& low, int64_t& high) const{
    double advances_per_second = 1 / m_chase.recovery().clock.tick_seconds;
    //  The rolls start 2 advances after using the rod, and 85 after reeling in.
    int64_t shift = 85 - 2;
    //  At least 180 seconds, enough for the bite and for finding the state again in the
    //  dialogue box.
    low = (int64_t)(180 * advances_per_second) + shift;
    high = (int64_t)(MAX_REEL_SECONDS * advances_per_second) + shift;
    low = std::max<int64_t>(low, 1);
    high = std::max(high, low);
}



struct FishingRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspWildArea area;
    bool feebas = false;
    uint8_t bite_rate = 100;
    std::string species;
    //  The species whose gender ratio the reel-in filters use.
    std::string reel_species;
    BdspRngFilterSnapshot filters;

    //  The rod step.
    FishingRodRoll rod_roll;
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

    std::string rolled_species(const FishingRodRoll& roll) const{
        return feebas && roll.feebas ? std::string(FEEBAS) : area.slots[roll.slot].species;
    }
};


bool FishingRng::reach_rod_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    TargetChaseConfig config = rod_chase_config();
    uint64_t span = 2;      //  from using the rod to its first roll

    auto rod_wanted = [&](const FishingRodRoll& roll){
        return roll.bite < attempt.bite_rate
            && (attempt.species == BDSP_SPECIES_ANY || attempt.species == attempt.rolled_species(roll));
    };
    auto reel_wanted = [&](const BdspPokemonResult& result){
        return bdsp_filter_wants(attempt.filters, result);
    };

    //  Rod advances with a wanted reel-in advance in the window after them.
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        std::vector<uint64_t> ret;
        int64_t low = 0;
        int64_t high = 0;
        reel_window(low, high);
        CancellableScope& scope = context;
        BdspStaticSearcher reel(state, reel_template(attempt.reel_species), 0, synchronize_nature());
        std::vector<BdspRngHit> reel_hits = reel.scan(
            from + low, to + high, reel_wanted, false, &scope
        );
        if (reel_hits.empty()){
            return ret;
        }

        Xorshift128 rng(state);
        rng.advance(from);
        size_t index = 0;
        for (uint64_t advance = from; advance <= to; advance++, rng.next()){
            if ((advance - from) % 65536 == 0){
                scope.throw_if_cancelled();
            }
            while (index < reel_hits.size() && reel_hits[index].advances < advance + low){
                index++;
            }
            if (index >= reel_hits.size()){
                break;
            }
            if (reel_hits[index].advances > advance + high){
                continue;
            }
            if (!rod_wanted(roll_rod(rng, attempt.area))){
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
        const Xorshift128State& state = m_chase.recovery().state;
        Xorshift128 rng(state);
        rng.advance(target_advance);
        attempt.rod_roll = roll_rod(rng, attempt.area);
        std::string species = attempt.rolled_species(attempt.rod_roll);

        int64_t low = 0;
        int64_t high = 0;
        reel_window(low, high);
        BdspStaticSearcher reel(state, reel_template(species), 0, synchronize_nature());
        std::vector<BdspRngHit> hits = reel.scan(
            target_advance + low, target_advance + high, reel_wanted, true
        );
        if (hits.empty()){
            TARGET_DISPLAY.set_note("No reel-in target after this rod target.");
            return;
        }
        attempt.planned = hits[0].result;
        TARGET_DISPLAY.set_target(attempt.planned, target_advance);
        env.log("Rod target advance " + std::to_string(target_advance) + ": "
            + species + ". Reel-in target " + std::to_string(hits[0].advances) + " ("
            + signed_offset(hits[0].advances, target_advance) + "): "
            + attempt.planned.to_string() + ", height " + std::to_string(attempt.planned.height)
            + ", weight " + std::to_string(attempt.planned.weight) + ".", COLOR_BLUE);
    };

    if (!reach_and_hold(
        env, context, m_chase, config, span, search, show_target, nullptr, "Using the rod",
        [this]{ return seconds_left_in_day(); }
    )){
        attempt.failure = m_chase.failure();
        return false;
    }

    if (!m_chase.clock_trusted()){
        env.log("The clock could not be confirmed before this press, so its offset may be off.", COLOR_ORANGE);
    }
    return true;
}


bool FishingRng::use_rod(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.stop_watching();

    //  Close the dialogue box the blinks were watched in, and open the item wheel.
    if (!close_overworld_dialog(env, context)){
        attempt.failure = "could not close the dialogue box";
        return false;
    }
    pbf_mash_button(context, BUTTON_PLUS, 1000ms);
    context.wait_for_all_requests();
    ItemWheelWatcher wheel_open(true);
    if (wait_until(env.console, context, 3000ms, {wheel_open}) < 0){
        attempt.failure = "the registered item wheel never opened";
        return false;
    }

    double x = 0;
    double y = 0;
    switch (ROD_DIRECTION){
    case ShortcutDirection::RIGHT:  x = +1; break;
    case ShortcutDirection::DOWN:   y = -1; break;
    case ShortcutDirection::LEFT:   x = -1; break;
    default: break;
    }

    attempt.rod_time = m_chase.press_time();
    if (!press_on_time(env, context, m_chase, "Rod used", [&]{
        pbf_move_right_joystick(context, {x, y}, 80ms, 0ms);
        context.wait_for_all_requests();
        return current_time();
    })){
        attempt.failure = "opening the item wheel took past the moment to use the rod";
        return false;
    }

    ItemWheelWatcher wheel_closed(false);
    if (wait_until(env.console, context, 2000ms, {wheel_closed}) < 0){
        attempt.failure = "the item wheel stayed open, so the rod was not used";
        return false;
    }

    //  A dialogue box without a bite first means that nothing bit.
    MarkDetector mark(env.console, {0.4, 0.2, 0.2, 0.5});
    ShortDialogWatcher no_bite;
    int ret = wait_until(env.console, context, 30000ms, {mark, no_bite});
    if (ret < 0){
        attempt.failure = "never saw how the cast ended";
        return false;
    }
    attempt.bite = ret == 0;
    return true;
}


bool FishingRng::hook_bite(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();

    ShortDialogWatcher landed;
    if (wait_until(env.console, context, 5000ms, {landed}) != 0){
        attempt.failure = "\"Landed a " + STRING_POKEMON + "!\" never came up";
        return false;
    }
    return true;
}


bool FishingRng::find_state_after_cast(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!close_overworld_dialog(env, context)){
        attempt.failure = "could not close the dialogue box after the cast";
        return false;
    }
    //  Time to put the rod away.
    pbf_wait(context, 1500ms);
    context.wait_for_all_requests();
    if (!m_chase.find_state_after_press(env, context, attempt.rod_time, 1000)){
        attempt.failure = m_chase.failure();
        return false;
    }
    return true;
}


bool FishingRng::reach_reel_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!m_chase.find_state_in_dialog(env, context, attempt.rod_time, 1000)){
        attempt.failure = m_chase.failure();
        return false;
    }

    BdspStaticTemplate tmpl = reel_template(attempt.rolled_species(attempt.rod_roll));
    uint64_t span = 85;     //  from reeling in to the rolls that make the Pokemon

    bool any_advance = false;
    TargetSearch wanted_search = static_target_search(
        tmpl, attempt.filters, context, synchronize_nature()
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
        BdspStaticSearcher searcher(m_chase.recovery().state, tmpl, 0, synchronize_nature());
        attempt.reel_result = searcher.generate(target_advance);
        TARGET_DISPLAY.set_target(attempt.reel_result, target_advance);
    };

    auto describe_target = [&]{
        return "Reel-in target advance " + std::to_string(m_chase.target_advance()) + ": "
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

    while (!reach_and_hold(
        env, context, m_chase, reel_chase_config(), span, search, show_target, describe_target,
        "Reeling in", seconds_left
    )){
        if (any_advance){
            attempt.failure = "reel-in: " + m_chase.failure();
            return false;
        }
        //  Reel in anyway, which still shows whether the rod step hit.
        env.log("No reel-in target in reach (" + m_chase.failure()
            + "). Reeling in at the next advance instead.", COLOR_ORANGE);
        any_advance = true;
    }

    if (!m_chase.clock_trusted()){
        env.log("The clock could not be confirmed before this press, so its offset may be off.", COLOR_ORANGE);
    }
    attempt.reel_aimed = !any_advance;
    attempt.reel_state = m_chase.recovery().state;
    attempt.reel_press = m_chase.press_advance();
    attempt.reel_target = m_chase.target_advance();
    return true;
}


bool FishingRng::reel_in(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.stop_watching();

    if (!press_on_time(env, context, m_chase, "Reeled in")){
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
        {{"Advance", std::to_string(attempt.reel_target)}, {"Details", attempt.reel_result.to_string()}},
        TAKE_VIDEO
    );
    if (shiny.shiny){
        //  Leave the shiny for the user to catch.
        stats.shinies++;
        if (attempt.reel_result.shiny != BdspShiny::None){
            stats.hits++;
        }
        env.log("The " + STRING_POKEMON + " is shiny. Stopping without catching it.", COLOR_BLUE);
        return BdspAttemptOutcome::Hit;
    }

    BdspObservedPokemon observed;
    if (!catch_and_read(env, context, LANGUAGE, BALL_SELECT.slug(), shiny.known, observed)){
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }

    //  Which advance near the reel-in made it.
    uint64_t press = attempt.reel_press;
    std::vector<FishingStatsMatch> matches = find_stats_matches(
        attempt.reel_state, fishing_candidates(attempt.area, attempt.feebas),
        press > 10 ? press - 10 : 0, press + 200, observed,
        synchronize_nature()
    );

    //  Sorted by advance. Different levels at the same advance are fine.
    if (matches.empty() || matches.front().advance != matches.back().advance){
        env.log("Could not tell which reel-in advance that was.", COLOR_ORANGE);
        stats.missed++;
        return BdspAttemptOutcome::Missed;
    }
    const FishingStatsMatch& match = matches[0];
    std::string expected = attempt.rolled_species(attempt.rod_roll);
    env.log("Caught " + match.species + " Lv " + std::to_string(match.level) + ", "
        + match.pokemon.to_string() + ", height " + std::to_string(match.pokemon.height)
        + ", weight " + std::to_string(match.pokemon.weight) + ". Expected " + expected + ".",
        COLOR_BLUE);
    log_landing(env.logger(), attempt.reel_target, match.advance);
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
            env, NOTIFICATION_HIT, "Fishing Target Hit", match.advance,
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
    attempt.feebas = feebas_possible();
    attempt.bite_rate = LEAD == BdspFishingLead::NoGuard ? (uint8_t)100 : bite_rate(ROD);
    attempt.species = SPECIES.slug();
    attempt.reel_species = attempt.species != BDSP_SPECIES_ANY
        ? attempt.species
        : attempt.area.slots[0].species;

    m_chase.reset_attempt();
    if (!m_chase.watch_player_eye(env, context, EYE_BOX, DRAW_EYE_BOX, USE_EYE_BOX)){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, m_chase.failure());
    }
    if (!m_chase.solve_state(env, context, rod_chase_config())){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, m_chase.failure());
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

    if (!hook_bite(env, context, attempt)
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

    m_chase.reset_run();

    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    loop.chase = &m_chase;
    if (SET_CLOCK && feebas_possible()){
        loop.reset_first = true;
        loop.before_reset = [&]{
            set_clock_hour_from_home(env, context, 0);
            m_clock_set_at = current_time();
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
