/*  BDSP Egg RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Exceptions/FatalProgramException.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonTools/Async/InferenceSession.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Notification.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/Inference/Sounds/PokemonBDSP_ShinySoundDetector.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "PokemonBDSP/Programs/Eggs/PokemonBDSP_EggFeedback.h"
#include "PokemonBDSP/Programs/Eggs/PokemonBDSP_EggRoutines.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngExecution.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_DaycareNavigation.h"
#include "PokemonBDSP_EggRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  1 or 2 NPCs inside the daycare.
const uint8_t MAX_HUMANOIDS = 3;

//  Ticks from the pickup's B press to the door.
const uint64_t PICKUP_TICKS_BEFORE_DOOR = 1;

//  Advances from outside the door to the pickup (when height/weight is set).
const uint16_t DEFAULT_PICKUP_ADVANCES = 435;

//  The longest the egg is given to hatch.
const std::chrono::minutes HATCH_TIMEOUT(10);

//  Where the player's eye is inside the daycare. The player always stands in the same spot.
const ImageFloatBox DAYCARE_EYE_BOX(0.4759, 0.5017, 0.0259, 0.0490);


//  Every species with stats. The option keeps a reference, so this lives for the whole run.
static const StringSelectDatabase& species_database(){
    static const StringSelectDatabase database = [](){
        StringSelectDatabase ret;
        for (const auto& item : bdsp_rng_stats()){
            add_species_entry(ret, item.first);
        }
        return ret;
    }();
    return database;
}

static IntegerEnumDropdownDatabase make_ability_database(){
    IntegerEnumDropdownDatabase database;
    database.add(EnumEntry{0, "1", "Ability 1"});
    database.add(EnumEntry{1, "2", "Ability 2"});
    database.add(EnumEntry{2, "hidden", "Hidden Ability"});
    return database;
}

//  These eggs are one of two species, picked by the egg's gender.
static bool species_from_gender(const std::string& species){
    return species == "nidoran-f" || species == "nidoran-m"
        || species == "volbeat" || species == "illumise";
}

//  The species that hatched, for species picked by gender.
static std::string hatched_species(const std::string& species, BdspGender gender){
    if (species == "nidoran-f" || species == "nidoran-m"){
        return gender == BdspGender::Female ? "nidoran-f" : "nidoran-m";
    }
    if (species == "volbeat" || species == "illumise"){
        return gender == BdspGender::Female ? "illumise" : "volbeat";
    }
    return species;
}


EggRng_Descriptor::EggRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:EggRng",
        STRING_POKEMON + " BDSP", "Egg RNG",
        "",
        "Egg RNG manipulation at the Solaceon Town Day Care.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct EggRng_Descriptor::Stats : public StatsTracker{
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
std::unique_ptr<StatsTracker> EggRng_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


BdspEggParentOption::BdspEggParentOption(std::string label)
    : GroupOption(std::move(label), LockMode::LOCK_WHILE_RUNNING)
    , KIND(
        "<b>Gender:</b>",
        {
            {BdspEggParentKind::Male,       "male",       "Male"},
            {BdspEggParentKind::Female,     "female",     "Female"},
            {BdspEggParentKind::Genderless, "genderless", "Genderless"},
            {BdspEggParentKind::Ditto,      "ditto",      "Ditto"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspEggParentKind::Male
    )
    , IV_HP     ("<b>HP IV:</b>",      LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_ATK    ("<b>Atk IV:</b>",     LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_DEF    ("<b>Def IV:</b>",     LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_SPATK  ("<b>SpAtk IV:</b>",   LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_SPDEF  ("<b>SpDef IV:</b>",   LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_SPEED  ("<b>Speed IV:</b>",   LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , ABILITY(
        "<b>Ability:</b>",
        make_ability_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , NATURE(
        "<b>Nature:</b>",
        bdsp_nature_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , ITEM(
        "<b>Held item:</b>",
        {
            {BdspEggParentItem::None,        "none",         "None of these"},
            {BdspEggParentItem::Everstone,   "everstone",    "Everstone"},
            {BdspEggParentItem::DestinyKnot, "destiny-knot", "Destiny Knot"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspEggParentItem::None
    )
{
    PA_ADD_OPTION(KIND);
    PA_ADD_OPTION(IV_HP);
    PA_ADD_OPTION(IV_ATK);
    PA_ADD_OPTION(IV_DEF);
    PA_ADD_OPTION(IV_SPATK);
    PA_ADD_OPTION(IV_SPDEF);
    PA_ADD_OPTION(IV_SPEED);
    PA_ADD_OPTION(ABILITY);
    PA_ADD_OPTION(NATURE);
    PA_ADD_OPTION(ITEM);
}

BdspEggParent BdspEggParentOption::parent() const{
    BdspEggParent parent;
    parent.kind = KIND;
    parent.ivs.hp = IV_HP;
    parent.ivs.attack = IV_ATK;
    parent.ivs.defense = IV_DEF;
    parent.ivs.spatk = IV_SPATK;
    parent.ivs.spdef = IV_SPDEF;
    parent.ivs.speed = IV_SPEED;
    parent.ability = (uint8_t)ABILITY.current_value();
    parent.nature = (uint8_t)NATURE.current_value();
    parent.everstone = ITEM == BdspEggParentItem::Everstone;
    parent.destiny_knot = ITEM == BdspEggParentItem::DestinyKnot;
    return parent;
}


EggRng::EggRng()
    : LANGUAGE(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , TID(
        "<b>Trainer ID (TID):</b><br>"
        "The 16-bit TID, <i>not</i> the 6-digit ID displayed in game.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 65535
    )
    , SID(
        "<b>Secret ID (SID):</b><br>",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 65535
    )
    , PARENT_0("Parent 1")
    , PARENT_1("Parent 2")
    , SPECIES(
        "<b>Egg " + STRING_POKEMON + ":</b><br>"
        "The species that hatches from the egg.",
        species_database(),
        LockMode::LOCK_WHILE_RUNNING,
        bdsp_rng_stats().begin()->first
    )
    , COMPATIBILITY(
        "<b>Compatibility:</b><br>"
        "What the Day Care Man says about the parents.",
        {
            {BdspEggCompatibility::Low,    "low",    "\"The two don't really seem to like each other.\""},
            {BdspEggCompatibility::Medium, "medium", "\"The two seem to get along.\""},
            {BdspEggCompatibility::High,   "high",   "\"The two seem to get along very well.\""},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspEggCompatibility::Medium
    )
    , OVAL_CHARM(
        "<b>Oval Charm:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , MASUDA(
        "<b>Masuda method:</b><br>"
        "The parents come from games in different languages.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , SHINY_CHARM(
        "<b>Shiny Charm:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , FILTERS(
        "<b>Stop Conditions:</b><br>"
        "If the egg matches any one of these filters, the program will stop.",
        StatsHuntMiscFeatureFlags{
            /*action*/ false, /*shiny*/ true, /*gender*/ true, /*nature*/ true
        },
        /*allow_hidden_ability*/ true
    )
    , PICKUP_ADVANCES(
        "<b>Advances from the door to the pickup:</b> (developer mode)<br>"
        "The advances inside, from the B press to the door, are added to this.",
        LockMode::LOCK_WHILE_RUNNING,
        DEFAULT_PICKUP_ADVANCES, 0, 10000
    )
    , COLLECTION_DISPLAY(true)
    , MAX_RESETS(
        "<b>Maximum attempts:</b><br>"
        "Set this to zero to keep going until a target hatches.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 1000
    )
    , HITS_TO_COLLECT(
        "<b>Hits to collect:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1, 1, 30
    )
    , BOX_SLOTS_USED(
        "<b>Box slots already used:</b><br>"
        "Rows should be filled from left to right, top to bottom.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 29
    )
    , BIKE_DIRECTION(
        "<b>Bike in the registered item wheel:</b><br>"
        "Where the bike is in the wheel that Plus opens. The up slot must be empty.",
        ShortcutDirection_NotUp(),
        LockMode::LOCK_WHILE_RUNNING,
        ShortcutDirection::LEFT
    )
    , DEX_SEARCH_ADVANCES(
        "<b>Search this many advances ahead for a target:</b><br>"
        "Far targets are reached by scrolling the " + STRING_POKEDEX + ".",
        LockMode::UNLOCK_WHILE_RUNNING,
        1000000, 1000, 100000000
    )
    , TAKE_VIDEO(
        "<b>Take Video:</b><br>"
        "Record a video when a shiny hatches.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT(
        "Egg Target Hatched",
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATION_SHINY(
        "Shiny Egg Hatched",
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
    PA_ADD_OPTION(TID);
    PA_ADD_OPTION(SID);
    PA_ADD_OPTION(PARENT_0);
    PA_ADD_OPTION(PARENT_1);
    PA_ADD_OPTION(SPECIES);
    PA_ADD_OPTION(COMPATIBILITY);
    PA_ADD_OPTION(OVAL_CHARM);
    PA_ADD_OPTION(MASUDA);
    PA_ADD_OPTION(SHINY_CHARM);
    PA_ADD_OPTION(FILTERS);
    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_OPTION(PICKUP_ADVANCES);
    }
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);
    PA_ADD_OPTION(MAX_RESETS);
    PA_ADD_OPTION(HITS_TO_COLLECT);
    PA_ADD_OPTION(BOX_SLOTS_USED);
    PA_ADD_OPTION(BIKE_DIRECTION);
    PA_ADD_OPTION(DEX_SEARCH_ADVANCES);
    PA_ADD_OPTION(TAKE_VIDEO);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);
}


BdspDaycare EggRng::selected_daycare(Logger& logger) const{
    BdspDaycare daycare;
    daycare.parents[0] = PARENT_0.parent();
    daycare.parents[1] = PARENT_1.parent();

    //  Parent order is determined by gender, not dropoff order.
    auto rank = [](BdspEggParentKind kind) -> int{
        switch (kind){
        case BdspEggParentKind::Male:
        case BdspEggParentKind::Genderless:
            return 0;
        case BdspEggParentKind::Ditto:
            return 1;
        case BdspEggParentKind::Female:
            return 2;
        }
        return 0;
    };
    if (rank(daycare.parents[1].kind) < rank(daycare.parents[0].kind)){
        std::swap(daycare.parents[0], daycare.parents[1]);
        logger.log("Swapped the two parents to match the game's order: male or genderless, "
            "then Ditto, then female.");
    }

    bool oval = OVAL_CHARM;
    switch (COMPATIBILITY){
    case BdspEggCompatibility::Low:    daycare.compatibility = oval ? 40 : 20; break;
    case BdspEggCompatibility::Medium: daycare.compatibility = oval ? 80 : 50; break;
    case BdspEggCompatibility::High:   daycare.compatibility = oval ? 88 : 70; break;
    }

    const std::string& species = SPECIES.slug();
    const RngStats* stats = bdsp_rng_stats().get_nothrow(species);
    if (stats == nullptr){
        throw UserSetupError(logger, "No species data for " + species + ".");
    }
    daycare.gender_ratio = (uint8_t)stats->gender_threshold;
    daycare.species_from_gender = species_from_gender(species);

    daycare.masuda = MASUDA;
    daycare.shiny_charm = SHINY_CHARM;
    return daycare;
}

uint16_t EggRng::tsv() const{
    return (uint16_t)(TID ^ SID);
}

TargetChaseConfig EggRng::chase_config(double lead_seconds) const{
    TargetChaseConfig config;
    config.humanoids = 0;
    config.max_auto_humanoids = MAX_HUMANOIDS;
    config.lead_seconds = lead_seconds;
    config.dex_scrolling = true;
    config.dex_search_advances = DEX_SEARCH_ADVANCES;
    return config;
}


static bool possible_target_match(const BdspRngFilterSnapshot& filters, const BdspEggResult& egg){
    const BdspPokemonResult& pokemon = egg.pokemon;
    return filters.could_match(
        pokemon.shiny != BdspShiny::None, egg.pid_known,
        bdsp_gender_filter(pokemon.gender),
        bdsp_nature_to_checker_value(pokemon.nature),
        bdsp_ability_filter(pokemon.ability),
        bdsp_exact_ivs(pokemon.ivs)
    );
}

//  Whether some pickup would make the egg fail the filters, so the pickup must be aimed.
static bool pickup_matters(const BdspRngFilterSnapshot& filters, const BdspEggResult& egg){
    BdspPokemonResult pokemon = egg.pokemon;
    std::vector<BdspShiny> shinies;
    if (egg.pid_known){
        shinies.emplace_back(pokemon.shiny);
    }else{
        shinies = {BdspShiny::None, BdspShiny::Star};
    }
    for (BdspShiny shiny : shinies){
        pokemon.shiny = shiny;
        for (size_t height = 0; height < 256; height++){
            pokemon.height = (uint8_t)height;
            for (size_t weight = 0; weight < 256; weight++){
                pokemon.weight = (uint8_t)weight;
                if (!bdsp_filter_wants(filters, pokemon)){
                    return true;
                }
            }
        }
    }
    return false;
}


struct EggRng::Attempt{
    explicit Attempt(BdspRngFilterSnapshot p_filters)
        : filters(std::move(p_filters))
    {}

    BdspDaycare daycare;
    uint16_t tsv = 0;
    BdspRngFilterSnapshot filters;
    BdspEggResult target;
    uint64_t target_advance = 0;
    //  For notifications: the seeds and advance each step was aimed at, as shown.
    std::string egg_seeds;
    uint64_t egg_advance = 0;
    std::string pickup_seeds;
    uint64_t pickup_advance = 0;
    Xorshift128State egg_state;
    uint8_t humanoids = 1;
    WallClock step_time;    //  when the egg step's B press was planned
    bool pickup_aimed = false;
    BdspPokemonResult aimed;
    bool hatched = false;
    bool shiny_heard = false;
    VideoSnapshot shiny_screenshot;
    bool target_shiny = false;
    std::string failure;
};


BdspEggOutcome EggRng::abandon(SingleSwitchProgramEnvironment& env, const std::string& reason){
    env.log("Abandoning this attempt: " + reason, COLOR_ORANGE);
    TARGET_DISPLAY.set_note(reason);
    return BdspEggOutcome::Abandoned;
}


bool EggRng::find_state(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.reset_attempt();
    if (!m_chase.watch_player_eye(env, context, DAYCARE_EYE_BOX, nullptr)
        || !m_chase.solve_state(env, context, chase_config(1.0))
    ){
        attempt.failure = m_chase.failure();
        return false;
    }
    return true;
}


bool EggRng::wait_for_press(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_chase.stop_watching();
    WallClock press_time = m_chase.press_time();
    if (!wait_until_moment(context, env.logger(), press_time - 200ms)){
        attempt.failure = "the moment to press had already passed";
        return false;
    }
    return true;
}


bool EggRng::prepare_egg_step(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    env.log("Using the Super Repel and leaving the parents.", COLOR_BLUE);
    pbf_press_dpad(context, DPAD_UP, 160ms, 300ms);
    pbf_press_dpad(context, DPAD_DOWN, 160ms, 300ms);
    //  Super Repel must be at the top.
    if (!use_first_bag_item(env, context, BagPocket::OtherItems)){
        attempt.failure = "could not use the Super Repel";
        return false;
    }

    //  The egg is generated on the 180th step after dropping off the 2nd parent.
    //  Super Repel lasts 200 steps, so walking 21 before dropoff ends it at the 179th step.
    for (size_t c = 0; c < 21; c++){
        pbf_press_dpad(context, c % 2 == 0 ? DPAD_UP : DPAD_DOWN, 300ms, 300ms);
    }
    if (!drop_off_parents(env, context, 1)){
        attempt.failure = "could not leave the parents at the Day Care";
        return false;
    }

    env.log("Walking until the Super Repel runs out.", COLOR_BLUE);
    if (!walk_until_repel_ends(env, context)){
        attempt.failure = "the Super Repel did not run out";
        return false;
    }
    return true;
}


bool EggRng::take_egg_step(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!close_repel_messages(env, context)){
        attempt.failure = "could not close the Super Repel's messages";
        return false;
    }
    //  Turn toward the camera without stepping.
    pbf_press_dpad(context, DPAD_DOWN, 40ms, 1000ms);
    context.wait_for_all_requests();

    //  Without a reset since the last egg, its state is still known.
    bool found = false;
    if (m_state_kept){
        m_state_kept = false;
        WallClock last_press = m_chase.press_time();
        double seconds = std::chrono::duration<double>(current_time() - last_press).count();
        uint64_t margin = (uint64_t)(std::max(seconds, 0.0) * 100) + 10000;
        env.log("Finding the state again from the last egg's, " + tostr_default(seconds)
            + "s after its last press.", COLOR_BLUE);
        found = m_chase.find_state_after_press(env, context, last_press, margin);
        if (!found){
            env.log("Could not find the state again (" + m_chase.failure()
                + "). Finding it from scratch.", COLOR_ORANGE);
            m_chase.stop_watching();
        }
    }
    if (!found && !find_state(env, context, attempt)){
        return false;
    }

    //  1 second from leaving the blinks to the press.
    TargetChaseConfig config = chase_config(1.0);
    //  The egg check 2 advances after the press (not based on number of NPCs present).
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspEggSearcher searcher(state, attempt.daycare, attempt.tsv);
        std::vector<BdspEggHit> hits = searcher.scan(
            from, to,
            [&](const BdspEggResult& egg){ return possible_target_match(attempt.filters, egg); },
            false, &context
        );
        return hit_advances(hits);
    };
    auto show_target = [&](uint64_t target_advance){
        BdspEggSearcher searcher(m_chase.recovery().state, attempt.daycare, attempt.tsv);
        searcher.generate(target_advance, attempt.target);
        attempt.target_shiny = attempt.target.pid_known
            && attempt.target.pokemon.shiny != BdspShiny::None;
        TARGET_DISPLAY.set_target(attempt.target.pokemon, STATE_DISPLAY.from_first_state(target_advance));
    };
    auto describe_target = [&]{
        return "Egg target advance " + std::to_string(m_chase.target_advance()) + ": "
            + attempt.target.pokemon.to_string()
            + (attempt.target.pid_known ? "" : " (PID decided at pickup)");
    };
    if (!reach_and_hold(
        env, context, m_chase, config, 2, search, show_target, describe_target,
        "Taking the egg step"
    )){
        attempt.failure = m_chase.failure();
        return false;
    }

    if (!wait_for_press(env, context, attempt)){
        return false;
    }
    //  Hold down over the B press so a step happens right away.
    ssf_press_dpad(context, DPAD_RIGHT, 200ms, 500ms, 0ms);
    ssf_press_button(context, BUTTON_B, 0ms, 80ms, 0ms);
    pbf_wait(context, 800ms);
    context.wait_for_all_requests();
    env.log("Egg step taken at advance " + std::to_string(m_chase.press_advance()) + ".", COLOR_BLUE);

    attempt.target_advance = m_chase.target_advance();
    attempt.egg_seeds = STATE_DISPLAY.seeds();
    attempt.egg_advance = STATE_DISPLAY.from_first_state(attempt.target_advance);
    attempt.egg_state = m_chase.recovery().state;
    attempt.humanoids = m_chase.humanoids();
    attempt.step_time = m_chase.press_time();
    return true;
}


bool EggRng::pick_up_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    attempt.pickup_aimed = pickup_matters(attempt.filters, attempt.target);
    if (!attempt.pickup_aimed){
        env.log("The pickup does not change whether the egg passes. Collecting it.", COLOR_BLUE);
        if (!line_up_and_exit_daycare(env, context, 3)){
            attempt.failure = "could not walk out to the Day Care Man";
            return false;
        }
        pbf_move_left_joystick(context, {1, -1}, 300ms, 0ms);
        if (!collect_egg(env, context)){
            env.current_stats<EggRng_Descriptor::Stats>().missed++;
            attempt.failure = "the Day Care Man never offered the egg";
            return false;
        }
        return true;
    }

    //  Leave and come back in to make sure the player is lined up with the door.
    env.log("The pickup decides whether the egg passes. Leaving and coming back in to "
        "line up with the door.", COLOR_BLUE);
    if (!line_up_and_exit_daycare(env, context, 3) || !enter_daycare(env, context)){
        attempt.failure = "could not leave the Day Care and come back in";
        return false;
    }

    env.log("Finding the state again.", COLOR_BLUE);
    //  Face the camera without taking a step.
    pbf_press_dpad(context, DPAD_DOWN, 40ms, 200ms);
    //  The state from before the step is known, so a few blinks find it again.
    if (!m_chase.find_state_after_press(env, context, attempt.step_time, 5000)){
        env.log("Could not find the state again from before the step ("
            + m_chase.failure() + "). Finding it from scratch.", COLOR_ORANGE);
        m_chase.stop_watching();
        if (!find_state(env, context, attempt)){
            return false;
        }
    }

    //  1 second from leaving the blinks to the press.
    TargetChaseConfig config = chase_config(1.0);
    //  Each tick advances once per character: 2 advances with 1 NPC, 3 with 2 NPCs.
    uint64_t inside = PICKUP_TICKS_BEFORE_DOOR * m_chase.humanoids();
    uint64_t outside = STATIC_GLOBALS.DEVELOPER_MODE ? PICKUP_ADVANCES : DEFAULT_PICKUP_ADVANCES;
    uint64_t span = inside + outside;
    env.log("Aiming the pickup " + std::to_string(span) + " advances after the B press: "
        + std::to_string(inside) + " inside with " + std::to_string(m_chase.humanoids())
        + " character(s), and " + std::to_string(outside) + " from the door.");
    bool pid_rolled = !attempt.target.pid_known;
    BdspEggResult picked = attempt.target;
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspEggPickupSearcher searcher(state, pid_rolled, attempt.tsv);
        std::vector<BdspEggPickupHit> hits = searcher.scan(
            from, to,
            [&](const BdspEggPickupResult& pickup){
                BdspEggResult egg = attempt.target;
                bdsp_apply_egg_pickup(egg, pickup);
                return bdsp_filter_wants(attempt.filters, egg.pokemon);
            },
            false, &context
        );
        return hit_advances(hits);
    };
    auto show_target = [&](uint64_t target_advance){
        BdspEggPickupSearcher searcher(m_chase.recovery().state, pid_rolled, attempt.tsv);
        picked = attempt.target;
        bdsp_apply_egg_pickup(picked, searcher.generate(target_advance));
        attempt.target_shiny = picked.pokemon.shiny != BdspShiny::None;
        TARGET_DISPLAY.set_target(picked.pokemon, STATE_DISPLAY.from_first_state(target_advance));
    };
    auto describe_target = [&]{
        return "Pickup target advance " + std::to_string(m_chase.target_advance()) + ": "
            + picked.pokemon.to_string();
    };
    if (!reach_and_hold(
        env, context, m_chase, config, span, search, show_target, describe_target,
        "Leaving for the pickup"
    )){
        attempt.failure = "pickup: " + m_chase.failure();
        return false;
    }
    attempt.aimed = picked.pokemon;
    attempt.pickup_seeds = STATE_DISPLAY.seeds();
    attempt.pickup_advance = STATE_DISPLAY.from_first_state(m_chase.target_advance());

    if (!wait_for_press(env, context, attempt)){
        return false;
    }
    //  Pickup timing starts from here.
    //  Hold the stick down over the B press so the run starts right away.
    WallClock b_time = m_chase.press_time();
    ssf_press_left_joystick(context, {0, -1}, 200ms, 500ms, 0ms);
    ssf_press_button(context, BUTTON_B, 0ms, 80ms, 0ms);
    double black_seconds = 1.10;
    if (!walk_to_daycare_man(env, context, &black_seconds)){
        attempt.failure = "could not walk out to the Day Care Man for the pickup";
        return false;
    }

    double shift = std::min(std::max(black_seconds - 1.10, -0.2), 0.2);
    Milliseconds yes_after_b = 6500ms - Milliseconds((int64_t)(shift * 1000));
    if (!collect_egg(env, context, b_time, yes_after_b)){
        //  The egg step missed, and no egg was generated.
        env.current_stats<EggRng_Descriptor::Stats>().missed++;
        attempt.failure = "the Day Care Man never offered the egg";
        return false;
    }
    context.wait_for_all_requests();
    return true;
}


void EggRng::hatch(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    env.log("Getting on the bike and hatching the egg.", COLOR_BLUE);

    //  Listen for the shiny sound the whole time.
    std::atomic<bool> heard(false);
    ShinySoundDetector detector(env.console.logger(), [&](float){
        if (!heard.exchange(true)){
            attempt.shiny_screenshot = env.console.video().snapshot();
        }
        return false;
    });
    std::vector<PeriodicInferenceCallback> callbacks;
    callbacks.emplace_back(detector);

    try{
        CancellableHolder<CancellableScope> scope(static_cast<CancellableScope&>(context));
        InferenceSession session(scope, env.console, callbacks);
        std::string failure;
        if (!hatch_egg(env, context, BIKE_DIRECTION, HATCH_TIMEOUT, failure)){
            //  Stop instead of resetting, so the egg and the screen can be looked at.
            throw FatalProgramException(
                ErrorReportMode::SEND_ERROR_REPORT,
                "The egg did not hatch: " + failure,
                env.console
            );
        }
        //  The hatch has started, so this only finishes it.
        hatch_egg(env.console, context, HATCH_TIMEOUT);
    }catch (OperationFailedException& e){
        //  Stop instead of resetting, so the egg and the screen can be looked at.
        throw FatalProgramException(
            ErrorReportMode::SEND_ERROR_REPORT,
            "The egg did not hatch: " + e.message(),
            env.console
        );
    }
    attempt.hatched = true;
    attempt.shiny_heard = heard.load();
    env.log(attempt.shiny_heard
        ? "Heard the shiny sound while hatching."
        : "No shiny sound while hatching.",
        COLOR_BLUE
    );
}


BdspEggOutcome EggRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    EggRng_Descriptor::Stats& stats = env.current_stats<EggRng_Descriptor::Stats>();

    BdspObservedPokemon observed;
    if (!navigate_to_party_summary(env, context, 0)){
        stats.errors++;
        return abandon(env, "could not reach the hatched " + STRING_POKEMON + "'s summary");
    }
    read_open_summary(env, context, LANGUAGE, false, false, observed);
    observed.level = 1;

    //  Which nearby advances make an egg that fits what was read.
    //  Level 1 stats don't narrow down IVs much, so this mostly catches nature/gender mismatches.
    uint64_t radius = 20 + 4 * (uint64_t)attempt.humanoids;
    uint64_t low = attempt.target_advance > radius ? attempt.target_advance - radius : 0;
    BdspEggSearcher searcher(attempt.egg_state, attempt.daycare, attempt.tsv);
    std::vector<uint64_t> fits;
    for (uint64_t advance = low; advance <= attempt.target_advance + radius; advance++){
        BdspEggResult egg;
        if (!searcher.generate(advance, egg)){
            continue;
        }
        const RngStats* species = bdsp_rng_stats().get_nothrow(
            hatched_species(SPECIES.slug(), egg.pokemon.gender)
        );
        if (species == nullptr){
            continue;
        }
        observed.base_stats = species->base_stats;
        observed.shiny_known = egg.pid_known;
        observed.shiny = attempt.shiny_heard;
        if (consistent_with(egg.pokemon, observed)){
            fits.emplace_back(advance);
        }
    }

    bool target_fits = std::find(fits.begin(), fits.end(), attempt.target_advance) != fits.end();
    bool hit = false;
    if (fits.size() == 1){
        log_landing(env.logger(), attempt.target_advance, fits[0]);
        hit = target_fits;
    }else if (fits.empty()){
        env.log("No advance within " + std::to_string(radius) + " of the target makes this egg.",
            COLOR_ORANGE);
    }else{
        std::string list;
        for (uint64_t advance : fits){
            list += (list.empty() ? "" : ", ") + std::to_string(advance);
        }
        env.log(std::to_string(fits.size()) + " advances fit what was read (" + list + ").",
            COLOR_ORANGE);
        if (target_fits){
            env.log("The target is one of them, so it counts as a hit.", COLOR_BLUE);
            hit = true;
        }
    }

    if (!hit){
        stats.missed++;
        //  A different egg can still pass, if the pickup did not matter for it.
        if (fits.size() == 1){
            BdspEggResult egg;
            searcher.generate(fits[0], egg);
            if (possible_target_match(attempt.filters, egg) && !pickup_matters(attempt.filters, egg)){
                env.log("It passes the filter anyway, so this one will do. Stopping.", COLOR_BLUE);
                return BdspEggOutcome::Hit;
            }
        }
        return BdspEggOutcome::Missed;
    }

    stats.hits++;
    if (attempt.pickup_aimed){
        env.log("The egg step hit. What the pickup decided (height, weight, and shininess "
            "without the Masuda method or Shiny Charm) cannot be checked here.", COLOR_BLUE);
        return BdspEggOutcome::HitUnchecked;
    }
    return BdspEggOutcome::Hit;
}


BdspEggOutcome EggRng::shiny_hatched(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    EggRng_Descriptor::Stats& stats = env.current_stats<EggRng_Descriptor::Stats>();
    stats.shinies++;
    if (attempt.target_shiny){
        stats.hits++;
        env.log("A shiny hatched and the target was shiny, so it counts as a hit.", COLOR_BLUE);
    }else{
        stats.missed++;
        env.log("A shiny hatched, though the target was not shiny.", COLOR_BLUE);
    }

    if (!attempt.shiny_screenshot){
        attempt.shiny_screenshot = env.console.video().snapshot();
    }
    if (TAKE_VIDEO){
        pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 5000ms);
        context.wait_for_all_requests();
    }
    return BdspEggOutcome::ShinyHatched;
}


BdspEggOutcome EggRng::run_attempt(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    attempt.daycare = selected_daycare(env.logger());
    attempt.tsv = tsv();

    if (!prepare_egg_step(env, context, attempt)
        || !take_egg_step(env, context, attempt)
        || !pick_up_egg(env, context, attempt)
    ){
        return abandon(env, attempt.failure);
    }
    if (!attempt.pickup_aimed){
        attempt.aimed = attempt.target.pokemon;
    }
    hatch(env, context, attempt);
    if (attempt.shiny_heard){
        return shiny_hatched(env, context, attempt);
    }
    return check_outcome(env, context, attempt);
}


void EggRng::keep_egg(SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t box_slot){
    env.log("Putting the hatched " + STRING_POKEMON + " in box slot " + std::to_string(box_slot + 1)
        + ", turning down the next egg, taking the parent back and saving.", COLOR_BLUE);
    //  Back to the overworld, from the summary if it was read.
    pbf_mash_button(context, BUTTON_B, 5000ms);
    if (!open_box(env, context)){
        throw FatalProgramException(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Could not open the box to put the hatched " + STRING_POKEMON + " away.",
            env.console
        );
    }
    deposit_party_slot_to_coordinate(context, 1, box_slot / 6, box_slot % 6);
    box_to_overworld(env.console, context);

    std::string failure;
    if (!return_to_daycare_counter(env, context, BIKE_DIRECTION, failure)){
        throw FatalProgramException(ErrorReportMode::SEND_ERROR_REPORT, failure, env.console);
    }
    if (!pick_up_parent(env, context)){
        throw FatalProgramException(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Could not take the parent back from the Day Care Lady.",
            env.console
        );
    }
    if (!save_from_menu(env, context)){
        throw FatalProgramException(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Could not save the game.",
            env.console
        );
    }
}


void EggRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    EggRng_Descriptor::Stats& stats = env.current_stats<EggRng_Descriptor::Stats>();

    //  Fail now rather than after the first walk.
    selected_daycare(env.logger());

    m_chase.reset_run();
    m_state_kept = false;

    //  The first attempt starts from where the user left the game.
    //  After a hatched egg is kept and the game saved, the next one starts from there too.
    bool reset = false;
    uint64_t attempts = 0;
    uint16_t kept = 0;
    uint16_t hits = 0;
    std::string stopped;
    while (true){
        if (MAX_RESETS != 0 && attempts >= MAX_RESETS){
            stopped = "Reached the attempt limit.";
            env.log(stopped, COLOR_ORANGE);
            break;
        }
        attempts++;

        bool started = true;
        if (reset){
            stats.resets++;
            env.update_stats();
            go_home(env.console, context);
            started = reset_game_from_home(
                env, env.console, context,
                ConsoleSettings::instance().TOLERATE_SYSTEM_UPDATE_MENU_FAST
            );
            m_chase.game_reloaded();
        }

        Attempt attempt(FILTERS.make_snapshot());
        BdspEggOutcome outcome = BdspEggOutcome::Abandoned;
        if (started){
            try{
                outcome = run_attempt(env, context, attempt);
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

        bool hit = outcome == BdspEggOutcome::Hit
            || outcome == BdspEggOutcome::HitUnchecked
            || outcome == BdspEggOutcome::ShinyHatched;
        //  The height and weight are never read, so only what was aimed for can be shown.
        std::string size = attempt.pickup_aimed
            ? "\nAimed for a height value of " + std::to_string(attempt.aimed.height)
                + " and a weight value of " + std::to_string(attempt.aimed.weight) + "."
            : "";
        //  The seeds and advances aimed at, to look the egg up in PokeFinder.
        std::vector<std::pair<std::string, std::string>> fields{
            {"Seeds", attempt.egg_seeds},
            {"Egg Advance", std::to_string(attempt.egg_advance)},
        };
        if (attempt.pickup_aimed){
            if (attempt.pickup_seeds != attempt.egg_seeds){
                fields.emplace_back("Pickup Seeds", attempt.pickup_seeds);
            }
            fields.emplace_back("Pickup Advance", std::to_string(attempt.pickup_advance));
        }
        if (outcome == BdspEggOutcome::ShinyHatched){
            //  A shiny means the egg step hit, so the IVs are the target's.
            const VideoSnapshot& screenshot = attempt.shiny_screenshot;
            fields.emplace_back("Details", "IVs: " + attempt.aimed.ivs.to_string() + size);
            send_program_notification(
                env, NOTIFICATION_SHINY, COLOR_STAR_SHINY, "Shiny Egg Hatched",
                std::move(fields),
                "",
                screenshot ? (ImageViewRGB32)screenshot : ImageViewRGB32(),
                true
            );
        }else if (hit){
            fields.emplace_back("Details", (outcome == BdspEggOutcome::Hit
                ? std::string("The egg matches the target.")
                : std::string("The egg step hit. Check the shininess by hand.")) + size);
            send_program_notification(
                env, NOTIFICATION_HIT, COLOR_GREEN, "Egg Target Hatched",
                std::move(fields),
                ""
            );
        }
        if (hit){
            hits++;
        }

        //  Keep every egg that hatched, and never reset past one.
        reset = true;
        m_state_kept = false;
        if (attempt.hatched){
            uint8_t box_slot = (uint8_t)(BOX_SLOTS_USED + kept);
            keep_egg(env, context, box_slot);
            kept++;
            reset = false;
            m_state_kept = true;
        }

        env.update_stats();

        if (hits >= HITS_TO_COLLECT){
            stopped = "Collected " + std::to_string(hits) + " hit(s).";
            env.log(stopped, COLOR_BLUE);
            break;
        }
        if (BOX_SLOTS_USED + kept >= 30){
            stopped = "The box is full.";
            env.log(stopped, COLOR_ORANGE);
            break;
        }
    }

    env.update_stats();
    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH, stopped);
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}


}
}
}
