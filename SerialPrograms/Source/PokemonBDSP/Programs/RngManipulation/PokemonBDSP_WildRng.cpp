/*  BDSP Wild RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cctype>
#include <chrono>
#include <functional>
#include <memory>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_EncountersDatabase.h"
#include "Pokemon/Pokemon_LocationsDatabase.h"
#include "Pokemon/Pokemon_RngStatsDatabase.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "VideoGames/PokemonSwSh/Resources/PokemonSwSh_PokemonSprites.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngExecution.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetChase.h"
#include "PokemonBDSP_WildRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


const uint8_t MAX_AUTO_HUMANOIDS = 100;

const char* SPECIES_ANY = "any";

const uint8_t DEFAULT_HONEY_DELAY = 3;


static const RngStatsDatabase& bdsp_rng_stats(){
    static const RngStatsDatabase database("PokemonBDSP/Rng/BaseStats.json");
    return database;
}

static StringSelectDatabase make_species_database(const std::vector<EncounterSlot>* slots){
    StringSelectDatabase database;
    database.add_entry(StringSelectEntry(SPECIES_ANY, "Any"));
    if (slots == nullptr){
        return database;
    }
    for (const EncounterSlot& slot : *slots){
        if (database.search_index_by_slug(slot.species) != (size_t)0 - 1){
            continue;
        }
        std::string display = slot.species;
        try{
            display = get_pokemon_name(slot.species).display_name();
        }catch (...){}
        const SpriteDatabase::Sprite* sprite = PokemonSwSh::ALL_POKEMON_SPRITES().get_nothrow(slot.species);
        database.add_entry(StringSelectEntry(slot.species, display, sprite ? sprite->icon : ImageViewRGB32()));
    }
    return database;
}

static IntegerEnumDropdownDatabase make_nature_database(){
    IntegerEnumDropdownDatabase database;
    for (uint8_t c = 0; c < 25; c++){
        std::string name = bdsp_nature_name(c);
        std::string slug = name;
        for (char& ch : slug){
            ch = (char)std::tolower((unsigned char)ch);
        }
        database.add(EnumEntry{c, slug, name});
    }
    return database;
}


WildRng_Descriptor::WildRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:WildRng",
        STRING_POKEMON + " BDSP", "Wild RNG",
        "",
        "Wild encounter RNG manipulation using the player's blinks and Honey.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct WildRng_Descriptor::Stats : public StatsTracker{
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
std::unique_ptr<StatsTracker> WildRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


WildRng::WildRng()
    : LANGUAGE(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , GAME_VERSION(
        "<b>Game:</b>",
        {
            {BdspGameVersion::BrilliantDiamond, "bd", "Brilliant Diamond"},
            {BdspGameVersion::ShiningPearl,     "sp", "Shining Pearl"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspGameVersion::BrilliantDiamond
    )
    , LOCATIONS_DATABASE(make_locations_database("PokemonBDSP/Rng/Locations.json"))
    , LOCATION(
        "<b>Location:</b>",
        LOCATIONS_DATABASE,
        LockMode::LOCK_WHILE_RUNNING,
        "route_201"
    )
    , ENCOUNTER(
        "<b>Encounter:</b><br>"
        "Grass also covers caves.",
        {
            {BdspWildEncounter::Grass,   "grass",   "Grass"},
            {BdspWildEncounter::Surfing, "surfing", "Surfing"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspWildEncounter::Grass
    )
    , TIME_OF_DAY(
        "<b>Time of day:</b><br>"
        "Some grass encounters change with the time of day.",
        {
            {BdspTimeOfDay::Morning, "morning", "Morning"},
            {BdspTimeOfDay::Day,     "day",     "Day"},
            {BdspTimeOfDay::Night,   "night",   "Night"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspTimeOfDay::Day
    )
    , SWARM(
        "<b>Swarm:</b><br>"
        "Check this if there is a swarm at this location.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , LEAD(
        "<b>Lead " + STRING_POKEMON + "'s ability:</b>",
        {
            {BdspWildLead::None,        "none",        "None of these"},
            {BdspWildLead::Synchronize, "synchronize", "Synchronize"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspWildLead::None
    )
    , SYNCHRONIZE_NATURE(
        "<b>Synchronize nature:</b>",
        make_nature_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , SPECIES_DATABASE(make_species_database(nullptr))
    , SPECIES(
        "<b>Target " + STRING_POKEMON + ":</b>",
        SPECIES_DATABASE,
        LockMode::LOCK_WHILE_RUNNING,
        SPECIES_ANY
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
    , HUMANOIDS(
        "<b>Characters that blink:</b><br>"
        "How many people at this location roll for blinks, including the player and ones "
        "off screen. Zero finds the number from the blinks (up to "
        + std::to_string(MAX_AUTO_HUMANOIDS) + ").",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, MAX_AUTO_HUMANOIDS
    )
    , ADVANCES_CORRECTION(
        "<b>Advances Correction:</b><br>"
        "Raise this if attempts keep landing late, and lower it if they land early. "
        "This can change from place to place.",
        LockMode::LOCK_WHILE_RUNNING,
        0, (int8_t)(-(int)DEFAULT_HONEY_DELAY), 20
    )
    , AUTO_CORRECT(
        "<b>Correct automatically:</b><br>"
        "Change the correction above during the run when several attempts in a row land early or late. "
        "The current value is shown under Target.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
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
        "<b>Set the Switch's clock at each reset:</b><br>"
        "Before each reset, set the clock to the start of the chosen time of day "
        "to ensure the target is available.<br>"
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
    , NOTIFICATION_SHINY(
        "Shiny Wild " + STRING_POKEMON,
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATIONS({
        &NOTIFICATION_SHINY,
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
    PA_ADD_OPTION(GAME_VERSION);
    PA_ADD_OPTION(LOCATION);
    PA_ADD_OPTION(ENCOUNTER);
    PA_ADD_OPTION(TIME_OF_DAY);
    PA_ADD_OPTION(SWARM);
    PA_ADD_OPTION(LEAD);
    PA_ADD_OPTION(SYNCHRONIZE_NATURE);
    PA_ADD_OPTION(SPECIES);
    PA_ADD_OPTION(FILTERS);
    PA_ADD_OPTION(EYE_BOX);
    PA_ADD_OPTION(DRAW_EYE_BOX);
    PA_ADD_OPTION(USE_EYE_BOX);
    PA_ADD_OPTION(HUMANOIDS);
    PA_ADD_OPTION(ADVANCES_CORRECTION);
    PA_ADD_OPTION(AUTO_CORRECT);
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
    ENCOUNTER.add_listener(*this);
    TIME_OF_DAY.add_listener(*this);
    SWARM.add_listener(*this);
    LEAD.add_listener(*this);
    WildRng::on_config_value_changed(this);
}


void WildRng::on_config_value_changed(void*){
    SYNCHRONIZE_NATURE.set_visibility(
        LEAD == BdspWildLead::Synchronize ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );
    ConfigOptionState grass = ENCOUNTER == BdspWildEncounter::Grass
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;
    SWARM.set_visibility(grass);
    //  The time of day and the clock only matter where they change the encounters.
    ConfigOptionState timed = time_of_day_matters()
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;
    TIME_OF_DAY.set_visibility(timed);
    SET_CLOCK.set_visibility(timed);

    //  List only the species the chosen encounter table has.
    BdspWildArea area;
    std::string table;
    const std::vector<EncounterSlot>* slots = find_slots(area, table, TIME_OF_DAY);
    std::lock_guard<std::mutex> lg(m_species_lock);
    if (slots != m_species_slots){
        m_species_slots = slots;
        SPECIES.set_database(
            std::make_shared<const StringSelectDatabase>(make_species_database(slots)),
            SPECIES_ANY
        );
    }
}


const std::vector<EncounterSlot>* WildRng::find_slots(
    BdspWildArea& area, std::string& table, BdspTimeOfDay time_of_day
) const{
    static const EncountersDatabase BD("PokemonBDSP/Rng/EncounterSlotsBD.json");
    static const EncountersDatabase SP("PokemonBDSP/Rng/EncounterSlotsSP.json");
    const EncountersDatabase& database = GAME_VERSION == BdspGameVersion::BrilliantDiamond ? BD : SP;

    //  Most specific table first: the time of day and swarm tables only exist where
    //  they change something.
    std::vector<std::string> types;
    if (ENCOUNTER == BdspWildEncounter::Surfing){
        area.type = BdspEncounterType::Surfing;
        types.emplace_back("surfing");
    }else{
        area.type = BdspEncounterType::Grass;
        std::string time;
        switch (time_of_day){
        case BdspTimeOfDay::Morning: time = ""; break;
        case BdspTimeOfDay::Day:     time = "_day"; break;
        case BdspTimeOfDay::Night:   time = "_night"; break;
        }
        if (SWARM){
            types.emplace_back("grass" + time + "_swarm");
            types.emplace_back("grass_swarm");
        }
        types.emplace_back("grass" + time);
        types.emplace_back("grass");
    }

    const std::string& location = LOCATION.slug();
    const std::vector<EncounterSlot>* slots = nullptr;
    for (const std::string& type : types){
        const auto* locations = database.get_nothrow(type);
        if (locations == nullptr){
            continue;
        }
        auto iter = locations->find(location);
        if (iter != locations->end()){
            slots = &iter->second;
            break;
        }
    }
    table = types.back();
    return slots;
}

bool WildRng::time_of_day_matters() const{
    if (ENCOUNTER == BdspWildEncounter::Surfing){
        return false;
    }
    BdspWildArea area;
    std::string table;
    const std::vector<EncounterSlot>* morning = find_slots(area, table, BdspTimeOfDay::Morning);
    const std::vector<EncounterSlot>* day = find_slots(area, table, BdspTimeOfDay::Day);
    const std::vector<EncounterSlot>* night = find_slots(area, table, BdspTimeOfDay::Night);
    return morning != day || day != night;
}

BdspWildArea WildRng::selected_area(Logger& logger) const{
    BdspWildArea area;
    std::string table;
    const std::vector<EncounterSlot>* slots = find_slots(area, table, TIME_OF_DAY);
    if (slots == nullptr){
        throw UserSetupError(logger, "This location has no " + table + " encounters.");
    }

    for (const EncounterSlot& slot : *slots){
        const RngStats* stats = bdsp_rng_stats().get_nothrow(slot.species);
        if (stats == nullptr){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION,
                "No species data for " + slot.species + ".");
        }
        area.slots.emplace_back(BdspWildSlot{
            slot.species, slot.minlevel, slot.maxlevel, (uint8_t)stats->gender_threshold
        });
    }
    return area;
}

void WildRng::time_of_day_hours(uint8_t& start, uint8_t& end) const{
    BdspWildArea area;
    std::string table;
    bool morning_is_day =
        find_slots(area, table, BdspTimeOfDay::Morning) == find_slots(area, table, BdspTimeOfDay::Day);
    switch (TIME_OF_DAY){
    case BdspTimeOfDay::Morning:
        start = 4;
        end = morning_is_day ? 20 : 10;
        return;
    case BdspTimeOfDay::Day:
        start = morning_is_day ? 4 : 10;
        end = 20;
        return;
    case BdspTimeOfDay::Night:
        start = 20;
        end = 28;
        return;
    }
}

double WildRng::seconds_left_in_time_of_day() const{
    if (!SET_CLOCK || !time_of_day_matters()){
        return -1;
    }
    uint8_t start = 0;
    uint8_t end = 0;
    time_of_day_hours(start, end);
    double elapsed = std::chrono::duration_cast<std::chrono::duration<double>>(
        current_time() - m_clock_set_at
    ).count();
    double left = (double)(end - start) * 3600 - elapsed - 600;
    return left > 0 ? left : 0;
}


BdspLead WildRng::selected_lead() const{
    BdspLead lead;
    if (LEAD == BdspWildLead::Synchronize){
        lead.kind = BdspLeadKind::Synchronize;
        lead.synchronize_nature = (uint8_t)SYNCHRONIZE_NATURE.current_value();
    }
    return lead;
}


bool WildRng::wanted(
    const BdspRngFilterSnapshot& filters, const BdspWildArea& area, const std::string& species,
    const BdspWildResult& result
) const{
    if (species != SPECIES_ANY && area.slots[result.slot].species != species){
        return false;
    }
    return bdsp_filter_wants(filters, result.pokemon);
}



//  With the bag open, whether its cursor is on the Honey. Checks a few frames, in case the
//  bag is still opening.
static bool bag_on_honey(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    context.wait_for_all_requests();
    for (size_t c = 0; c < 5; c++){
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame
            && bag_pocket_position(*frame.frame) == (int)BagPocket::OtherItems
            && bag_cursor_position(*frame.frame) == 1
        ){
            return true;
        }
        context.wait_for(100ms);
    }
    return false;
}

//  From the overworld after a reset: open the bag, move its cursor onto the Honey, and
//  close it again. The game keeps the bag's cursor where it was, so getting the Honey
//  ready later takes only a few presses.
static bool leave_bag_on_honey(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  Right after a reset, the game may not take X yet.
    if (!open_start_menu(env, context, 5)){
        env.log("Could not open the menu.", COLOR_ORANGE);
        return false;
    }
    if (!move_menu_cursor_to(env.console, context, MenuCursorPosition::BAG)){
        env.log("Could not move the menu cursor to the bag.", COLOR_ORANGE);
        pbf_mash_button(context, BUTTON_B, 1s);
        return false;
    }
    //  Open the bag.
    pbf_press_button(context, BUTTON_A, 160ms, 2000ms);
    bool ready = bag_navigate_to_pocket(env.console, context, BagPocket::OtherItems)
        && bag_select_first_item(env.console, context);
    //  Out of the bag, then out of the menu.
    pbf_press_button(context, BUTTON_B, 160ms, 2000ms);
    pbf_press_button(context, BUTTON_B, 160ms, 1500ms);
    context.wait_for_all_requests();
    return ready;
}

//  Open the bag and leave the cursor on the Honey, ready to use it.
static bool ready_honey(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    if (!open_menu_from_blinks(env, context)){
        env.log("Could not open the menu from the blinks.", COLOR_ORANGE);
        return false;
    }
    if (!move_menu_cursor_to(env.console, context, MenuCursorPosition::BAG)){
        env.log("Could not move the menu cursor to the bag.", COLOR_ORANGE);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 2000ms);
    if (!bag_on_honey(env, context)){
        env.log("The bag is not on the Honey. Moving to it.", COLOR_ORANGE);
        if (!bag_navigate_to_pocket(env.console, context, BagPocket::OtherItems)){
            return false;
        }
        if (!bag_select_first_item(env.console, context)){
            return false;
        }
    }
    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
    context.wait_for_all_requests();
    return true;
}


struct WildRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspWildArea area;
    BdspLead lead;
    std::string species;
    BdspRngFilterSnapshot filters;

    BdspWildResult target;

    std::string failure;
};


BdspWildOutcome WildRng::abandon(SingleSwitchProgramEnvironment& env, const std::string& reason){
    env.log("Abandoning this attempt: " + reason, COLOR_ORANGE);
    TARGET_DISPLAY.set_note(reason);
    return BdspWildOutcome::Abandoned;
}


TargetChaseConfig WildRng::chase_config() const{
    TargetChaseConfig config;
    config.humanoids = HUMANOIDS;
    config.max_auto_humanoids = MAX_AUTO_HUMANOIDS;
    config.lead_seconds = 10;
    config.dex_scrolling = true;
    config.dex_search_advances = DEX_SEARCH_ADVANCES;
    return config;
}


bool WildRng::reach_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Attempt& attempt, const TargetChaseConfig& config
){
    int64_t honey_delay = std::max<int64_t>(0, DEFAULT_HONEY_DELAY + m_correction.value());
    uint64_t span = (uint64_t)honey_delay;

    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspWildSearcher scanner(state, attempt.area, 0, attempt.lead);
        std::vector<BdspWildHit> hits = scanner.scan(
            from, to,
            [&](const BdspWildResult& result){
                return wanted(attempt.filters, attempt.area, attempt.species, result);
            },
            false, &static_cast<CancellableScope&>(context)
        );
        std::vector<uint64_t> advances;
        for (const BdspWildHit& hit : hits){
            advances.emplace_back(hit.advances);
        }
        return advances;
    };
    auto show_target = [&](uint64_t target_advance){
        BdspWildSearcher searcher(m_chase.recovery().state, attempt.area, 0, attempt.lead);
        attempt.target = searcher.generate(target_advance);
        TARGET_DISPLAY.set_target(attempt.target.pokemon, target_advance);
    };

    if (!m_chase.reach_target(
        env, context, config, span, search,
        [this]{ return seconds_left_in_time_of_day(); },
        show_target
    )){
        attempt.failure = m_chase.failure();
        return false;
    }
    return true;
}


//  Wait until it is nearly time for the press.
//  False if the state moved while waiting, so the target may need to be realigned.
bool WildRng::hold_for_press(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Attempt& attempt, const TargetChaseConfig& config
){
    env.log(
        "Target advance " + std::to_string(m_chase.target_advance()) + ": "
        + attempt.area.slots[attempt.target.slot].species
        + " (slot " + std::to_string(attempt.target.slot) + "), "
        + attempt.target.pokemon.to_string(),
        COLOR_BLUE
    );
    env.log("Using the Honey at advance " + std::to_string(m_chase.press_advance()) + ", in "
        + tostr_default(m_chase.wait_seconds()) + "s.", COLOR_BLUE);
    return m_chase.hold_for_press(env, context, config);
}


bool WildRng::use_honey(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.stop_watching();

    if (!ready_honey(env, context)){
        attempt.failure = "could not get the Honey ready in the bag";
        return false;
    }

    const AdvanceClock& clock = m_chase.recovery().clock;
    WallClock press_time = m_chase.press_time();
    if (!wait_until_moment(context, env.logger(), press_time)){
        attempt.failure = "getting the Honey ready took past the moment to use it";
        return false;
    }
    WallClock released = press_timed_a(context);
    env.log("Honey used at advance " + std::to_string(m_chase.press_advance()) + ".", COLOR_BLUE);
    //  Where in the tick the press was aimed, and how long after that the press finished.
    double finished_after = std::chrono::duration_cast<std::chrono::duration<double>>(
        released - press_time
    ).count();
    env.log("The press was aimed " + tostr_fixed(clock.seconds_since_tick(press_time), 3)
        + "s after a tick (ticks are " + tostr_fixed(clock.tick_seconds, 3)
        + "s, press delay " + tostr_fixed(clock.press_delay_seconds, 3)
        + "s), and finished " + tostr_fixed(finished_after, 3) + "s after that.", COLOR_BLUE);
    return true;
}


BdspWildOutcome WildRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    WildRng_Descriptor::Stats& stats = env.current_stats<WildRng_Descriptor::Stats>();
    const BdspWildResult& target = attempt.target;

    BattleShinyCheck shiny = check_battle_shiny(
        env, context, true, 60s, true,
        NOTIFICATION_ERROR_RECOVERABLE, NOTIFICATION_SHINY, "Shiny Wild " + STRING_POKEMON,
        {{"Advance", std::to_string(m_chase.target_advance())}, {"Details", target.pokemon.to_string()}},
        TAKE_VIDEO
    );
    if (shiny.shiny){
        //  Leave the shiny for the user to catch.
        stats.shinies++;
        if (target.pokemon.shiny != BdspShiny::None){
            stats.hits++;
        }
        env.log("The " + STRING_POKEMON + " is shiny. Stopping without catching it.", COLOR_BLUE);
        return BdspWildOutcome::Hit;
    }

    std::string catch_failure;
    if (!catch_wild(env, context, LANGUAGE, BALL_SELECT.slug(), catch_failure)){
        env.log("The " + STRING_POKEMON + " was not caught (" + catch_failure
            + "), so it cannot be checked.", COLOR_ORANGE);
        stats.errors++;
        return shiny.shiny ? BdspWildOutcome::Hit : BdspWildOutcome::Unverifiable;
    }

    BdspObservedPokemon observed;
    if (!navigate_to_party_summary(env, context, 0)){
        env.log("Could not reach the caught " + STRING_POKEMON + "'s summary.", COLOR_ORANGE);
        stats.errors++;
        return shiny.shiny ? BdspWildOutcome::Hit : BdspWildOutcome::Unverifiable;
    }
    read_open_summary(env, context, LANGUAGE, shiny.shiny, shiny.known, observed);

    BdspHitIdentification hit = identify_wild_hit_advance(
        m_chase.recovery().state, attempt.area, attempt.lead, bdsp_rng_stats(),
        m_chase.target_advance(), 20 + 4 * (uint64_t)m_chase.humanoids(), observed
    );
    if (!hit.success){
        env.log("Could not tell which advance that was: " + hit.failure_reason, COLOR_ORANGE);
        const RngStats* target_stats = bdsp_rng_stats().get_nothrow(attempt.area.slots[target.slot].species);
        if (target_stats != nullptr){
            observed.base_stats = target_stats->base_stats;
            observed.level = target.pokemon.level;
            if (consistent_with(target.pokemon, observed)){
                env.log("What was read matches the target, so it counts as a hit.", COLOR_BLUE);
                stats.hits++;
                return BdspWildOutcome::Hit;
            }
        }
        stats.missed++;
        return shiny.shiny ? BdspWildOutcome::Hit : BdspWildOutcome::Missed;
    }


    log_landing(env.logger(), m_chase.target_advance(), hit.advance);
    if (!m_chase.clock_trusted()){
        env.log("The clock could not be confirmed before the press, so this landing does not "
            "count toward the correction.", COLOR_ORANGE);
    }else if (m_correction.record(env.logger(), hit.offset, m_chase.humanoids(), AUTO_CORRECT)){
        TARGET_DISPLAY.set_correction(m_correction.value());
    }
    if (hit.offset == 0){
        stats.hits++;
        return BdspWildOutcome::Hit;
    }
    stats.missed++;

    BdspWildSearcher searcher(m_chase.recovery().state, attempt.area, 0, attempt.lead);
    if (shiny.shiny || wanted(attempt.filters, attempt.area, attempt.species, searcher.generate(hit.advance))){
        env.log("It passes the filter anyway, so this one will do. Stopping.", COLOR_BLUE);
        return BdspWildOutcome::Hit;
    }
    return BdspWildOutcome::Missed;
}


BdspWildOutcome WildRng::run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    Attempt attempt(FILTERS.make_snapshot());
    attempt.area = selected_area(env.logger());
    attempt.lead = selected_lead();
    attempt.species = SPECIES.slug();

    if (!leave_bag_on_honey(env, context)){
        env.log("Could not leave the bag on the Honey. It will be found when it is needed.",
            COLOR_ORANGE);
    }
    m_chase.reset_attempt();
    TargetChaseConfig config = chase_config();
    if (!m_chase.watch_player_eye(env, context, EYE_BOX, DRAW_EYE_BOX, USE_EYE_BOX)){
        return abandon(env, m_chase.failure());
    }
    if (!m_chase.solve_state(env, context, config)){
        return abandon(env, m_chase.failure());
    }
    do{
        if (!reach_target(env, context, attempt, config)){
            return abandon(env, attempt.failure);
        }
    }while (!hold_for_press(env, context, attempt, config));
    if (!use_honey(env, context, attempt)){
        return abandon(env, attempt.failure);
    }
    return check_outcome(env, context, attempt);
}


void WildRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    WildRng_Descriptor::Stats& stats = env.current_stats<WildRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    //  Fail now rather than after the first state recovery.
    selected_area(env.logger());

    m_chase.reset_run();
    m_correction.reset(ADVANCES_CORRECTION);
    TARGET_DISPLAY.set_correction(m_correction.value());

    bool set_clock = SET_CLOCK && time_of_day_matters();
    if (SET_CLOCK && !set_clock){
        env.log("These encounters don't change with the time of day, so the clock is left alone.");
    }
    bool reset = set_clock;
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
            if (set_clock){
                uint8_t start = 0;
                uint8_t end = 0;
                time_of_day_hours(start, end);
                set_clock_hour_from_home(env, context, start);
                m_clock_set_at = current_time();
            }
            if (!reset_game_from_home(
                env, env.console, context,
                ConsoleSettings::instance().TOLERATE_SYSTEM_UPDATE_MENU_FAST
            )){
                started = false;
            }
            m_chase.game_reloaded();
        }

        bool done = false;
        if (started){
            reset = true;
            try{
                done = run_attempt(env, context) == BdspWildOutcome::Hit;
            }catch (OperationFailedException& e){
                stats.errors++;
                env.log("Attempt failed: " + e.message(), COLOR_RED);
            }catch (...){
                m_chase.stop_watching();
                throw;
            }
            m_chase.stop_watching();
        }

        stats.resets++;
        env.update_stats();

        if (done){
            break;
        }
    }

    env.update_stats();
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}




}
}
}
