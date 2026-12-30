/*  BDSP Egg RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Notification.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_DaycareNavigation.h"
#include "PokemonBDSP_EggRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  Advances from outside the door to the pickup (when height/weight is set).
const uint16_t DEFAULT_PICKUP_ADVANCES = 435;

//  Where the player's eye is inside the daycare. The player always stands in the same spot.
const ImageFloatBox DAYCARE_EYE_BOX(0.4759, 0.5017, 0.0259, 0.0490);


//  Every species with stats.
static std::shared_ptr<const StringSelectDatabase> species_database(){
    StringSelectDatabase database;
    for (const auto& item : bdsp_rng_stats()){
        add_species_entry(database, item.first);
    }
    return std::make_shared<const StringSelectDatabase>(std::move(database));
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

//  "size_known" is whether the pickup, which decides the height and weight, is included in "egg".
static BdspPokemonDetails egg_info(const std::string& species, const BdspEggResult& egg, bool size_known){
    BdspPokemonDetails ret(hatched_species(species, egg.pokemon.gender), egg.pokemon);
    ret.shiny_known = egg.pid_known;
    ret.size_known = size_known;
    if (!egg.pid_known){
        ret.log_note = "PID decided at pickup";
    }
    return ret;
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


EggRng::EggRng()
    : TID(
        "<b>Trainer ID (TID):</b><br>"
        "The 16-bit TID, <i>not</i> the 6-digit ID shown in game.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 65535
    )
    , SID(
        "<b>Secret ID (SID):</b><br>",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 65535
    )
    , PARENT_0("Parent 1", BdspEggParentKind::Female)
    , PARENT_1("Parent 2", BdspEggParentKind::Male)
    , SPECIES(
        "<b>Egg " + STRING_POKEMON + ":</b>",
        species_database(),
        LockMode::LOCK_WHILE_RUNNING,
        bdsp_rng_stats().begin()->first
    )
    , COMPATIBILITY(
        "<b>Compatibility:</b><br>"
        "What the Day Care Man says.",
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
        "The parents are from games in different languages.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , SHINY_CHARM(
        "<b>Shiny Charm:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , FILTERS(
        "Stop if the egg matches any of these filters.",
        /*allow_hidden_ability*/ true
    )
    , PICKUP_ADVANCES(
        "<b>Advances from the door to the pickup:</b> (developer mode)<br>"
        "Not counting the advances inside.",
        LockMode::LOCK_WHILE_RUNNING,
        DEFAULT_PICKUP_ADVANCES, 0, 10000
    )
    , MAX_RESETS("Maximum attempts:")
    , HITS_TO_COLLECT(
        "<b>Hits to collect:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1, 1, 30
    )
    , BOX_SLOTS_USED(
        "<b>Box slots already used:</b><br>"
        "Filled from left to right, top to bottom.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 29
    )
    , BIKE_DIRECTION(
        "<b>Bike in the registered item wheel:</b><br>"
        "The up slot must be empty.",
        ShortcutDirection_NotUp(),
        LockMode::LOCK_WHILE_RUNNING,
        ShortcutDirection::LEFT
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_HIT("Egg Target Hatched")
    , NOTIFICATION_SHINY("Shiny Egg Hatched")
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

    //  A male and a female, or one Ditto with anything else.
    BdspEggParentKind kind0 = daycare.parents[0].kind;
    BdspEggParentKind kind1 = daycare.parents[1].kind;
    bool can_breed = (kind0 == BdspEggParentKind::Ditto) != (kind1 == BdspEggParentKind::Ditto)
        || (kind0 == BdspEggParentKind::Male && kind1 == BdspEggParentKind::Female)
        || (kind0 == BdspEggParentKind::Female && kind1 == BdspEggParentKind::Male);
    if (!can_breed){
        throw UserSetupError(logger,
            "These parents cannot make an egg. Use a male and a female, or a Ditto and any other " + STRING_POKEMON + "."
        );
    }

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
        logger.info("Swapped the two parents to match the game's order: male or genderless, "
            "then Ditto, then female.");
    }

    bool oval = OVAL_CHARM;
    switch (COMPATIBILITY){
    case BdspEggCompatibility::Low:    daycare.compatibility = oval ? 40 : 20; break;
    case BdspEggCompatibility::Medium: daycare.compatibility = oval ? 80 : 50; break;
    case BdspEggCompatibility::High:   daycare.compatibility = oval ? 88 : 70; break;
    }

    const std::string& species = SPECIES.slug();
    daycare.gender_ratio = (uint8_t)bdsp_species_stats(species).gender_threshold;
    daycare.species_from_gender = species_from_gender(species);

    daycare.masuda = MASUDA;
    daycare.shiny_charm = SHINY_CHARM;
    return daycare;
}

TargetAdvancerConfig EggRng::advancer_config() const{
    TargetAdvancerConfig config;
    config.humanoids = 0;
    //  The player and 1 or 2 NPCs inside the daycare.
    config.max_auto_humanoids = 3;
    //  From leaving the blinks to the press.
    config.lead_seconds = 1.0;
    config.dex_scrolling = true;
    config.max_target_advances = DEX_SEARCH_ADVANCES;
    return config;
}


static bool possible_target_match(const BdspRngFilterSnapshot& filters, const BdspEggResult& egg){
    const BdspPokemonResult& pokemon = egg.pokemon;
    return filters.could_match(
        pokemon.shiny, egg.pid_known,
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
        shinies = {BdspShiny::None, BdspShiny::Star, BdspShiny::Square};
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
    bool pickup_aimed = false;
    //  For notifications: the egg aimed at, or the one that hatched if it is known to be another.
    BdspPokemonDetails aimed;
    bool hatched = false;
    bool shiny = false;     //  from the sound while hatching, or the summary
    VideoSnapshot shiny_screenshot;
    bool target_shiny = false;
    //  Both steps may have hit, but the height and weight cannot be checked here.
    bool hit_unchecked = false;
    std::string failure;
};


bool EggRng::find_state(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    if (!m_advancer.start_attempt(env, context, DAYCARE_EYE_BOX, advancer_config())){
        attempt.failure = m_advancer.failure();
        return false;
    }
    return true;
}


bool EggRng::find_state_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt,
    uint64_t margin
){
    if (m_advancer.find_state_after_press(env, context, margin)){
        return true;
    }
    env.log_warning("Could not find the state again (" + m_advancer.failure() + "). Finding it from scratch.");
    m_advancer.stop_watching();
    return find_state(env, context, attempt);
}


bool EggRng::wait_for_press(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    m_advancer.stop_watching();
    WallClock press_time = m_advancer.press_time();
    if (!wait_until_moment(context, env.logger(), press_time - 200ms)){
        attempt.failure = "the moment to press had already passed";
        return false;
    }
    return true;
}


bool EggRng::prepare_egg_step(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    env.log_info("Using the Super Repel and leaving the second parent.", COLOR_BLUE);
    pbf_press_dpad(context, DPAD_UP, 160ms, 300ms);
    pbf_press_dpad(context, DPAD_DOWN, 160ms, 300ms);
    //  Super Repel must be at the top.
    if (!use_first_bag_item(env.console, context, BagPocket::OtherItems)){
        attempt.failure = "could not use the Super Repel";
        return false;
    }

    //  The egg is generated on the 180th step after dropping off the 2nd parent.
    //  Super Repel lasts 200 steps, so walking 21 before dropoff ends it at the 179th step.
    for (size_t c = 0; c < 21; c++){
        pbf_press_dpad(context, c % 2 == 0 ? DPAD_UP : DPAD_DOWN, 300ms, 300ms);
    }
    if (!drop_off_parent(env, context)){
        attempt.failure = "could not leave the second parent at the Day Care";
        return false;
    }

    env.log_info("Walking until the Super Repel runs out.", COLOR_BLUE);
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
    if (m_state_kept){
        m_state_kept = false;
        WallClock last_press = m_advancer.press_time();
        double seconds = seconds_between(last_press, current_time());
        uint64_t margin = (uint64_t)(std::max(seconds, 0.0) * 100) + 10000;
        env.log_info("Finding the state again from the last egg's.", COLOR_BLUE);
        if (!find_state_again(env, context, attempt, margin)){
            return false;
        }
    }else if (!find_state(env, context, attempt)){
        return false;
    }

    //  The egg check 2 advances after the press (not based on number of NPCs present).
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspEggSearcher searcher(state, attempt.daycare, attempt.tsv);
        std::vector<BdspEggHit> hits = searcher.scan(
            from, to,
            [&](const BdspEggResult& egg){ return possible_target_match(attempt.filters, egg); },
            MAX_TARGET_MATCHES, &context
        );
        return hit_advances(hits);
    };
    auto describe_target = [&](uint64_t target_advance){
        BdspEggSearcher searcher(m_advancer.recovery().state, attempt.daycare, attempt.tsv);
        searcher.generate(target_advance, attempt.target);
        attempt.target_shiny = attempt.target.pid_known
            && attempt.target.pokemon.shiny != BdspShiny::None;
        return egg_info(SPECIES.slug(), attempt.target, false);
    };
    if (!reach_and_hold(
        env, context, m_advancer, advancer_config(), 2, search,
        TARGET_DISPLAY, STATE_DISPLAY, "Egg target", describe_target,
        "Taking the egg step"
    )){
        attempt.failure = m_advancer.failure();
        return false;
    }

    if (!wait_for_press(env, context, attempt)){
        return false;
    }
    //  Hold right over the B press so a step happens right away.
    ssf_press_dpad(context, DPAD_RIGHT, 200ms, 500ms, 0ms);
    ssf_press_button(context, BUTTON_B, 0ms, 80ms, 0ms);
    pbf_wait(context, 800ms);
    context.wait_for_all_requests();
    env.log_info("Egg step taken at advance " + std::to_string(m_advancer.press_advance()) + ".", COLOR_BLUE);

    attempt.target_advance = m_advancer.target_advance();
    attempt.egg_seeds = STATE_DISPLAY.seeds();
    attempt.egg_advance = STATE_DISPLAY.from_first_state(attempt.target_advance);
    attempt.egg_state = m_advancer.recovery().state;
    attempt.humanoids = m_advancer.humanoids();
    return true;
}


bool EggRng::pick_up_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    attempt.pickup_aimed = pickup_matters(attempt.filters, attempt.target);
    if (!attempt.pickup_aimed){
        env.log_info("The pickup does not change whether the egg passes. Collecting it.", COLOR_BLUE);
        if (!line_up_and_exit_daycare(env, context)){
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
    env.log_info("The pickup decides whether the egg passes. Leaving and coming back in to "
        "line up with the door.", COLOR_BLUE);
    if (!line_up_and_exit_daycare(env, context) || !enter_daycare(env, context)){
        attempt.failure = "could not leave the Day Care and come back in";
        return false;
    }

    env.log_info("Finding the state again.", COLOR_BLUE);
    //  Face the camera without taking a step.
    pbf_press_dpad(context, DPAD_DOWN, 40ms, 200ms);
    //  The state from before the step is known, so a few blinks find it again.
    if (!find_state_again(env, context, attempt, 5000)){
        return false;
    }

    //  One tick from the pickup's B press to the door.
    //  Each tick advances once per character: 2 advances with 1 NPC, 3 with 2 NPCs.
    uint64_t inside = m_advancer.humanoids();
    uint64_t outside = STATIC_GLOBALS.DEVELOPER_MODE ? PICKUP_ADVANCES : DEFAULT_PICKUP_ADVANCES;
    uint64_t span = inside + outside;
    bool pid_rolled = !attempt.target.pid_known;
    TargetSearch search = [&](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspEggPickupSearcher searcher(state, pid_rolled, attempt.tsv);
        std::vector<BdspEggPickupHit> hits = searcher.scan(
            from, to,
            [&](const BdspEggPickupResult& pickup){
                BdspEggResult egg = attempt.target;
                bdsp_apply_egg_pickup(egg, pickup);
                return bdsp_filter_wants(attempt.filters, egg.pokemon);
            },
            MAX_TARGET_MATCHES, &context
        );
        return hit_advances(hits);
    };
    auto describe_target = [&](uint64_t target_advance){
        BdspEggPickupSearcher searcher(m_advancer.recovery().state, pid_rolled, attempt.tsv);
        BdspEggResult picked = attempt.target;
        bdsp_apply_egg_pickup(picked, searcher.generate(target_advance));
        attempt.target_shiny = picked.pokemon.shiny != BdspShiny::None;
        attempt.aimed = egg_info(SPECIES.slug(), picked, true);
        return attempt.aimed;
    };
    if (!reach_and_hold(
        env, context, m_advancer, advancer_config(), span, search,
        TARGET_DISPLAY, STATE_DISPLAY, "Pickup target", describe_target,
        "Leaving for the pickup"
    )){
        attempt.failure = "pickup: " + m_advancer.failure();
        return false;
    }
    attempt.pickup_seeds = STATE_DISPLAY.seeds();
    attempt.pickup_advance = STATE_DISPLAY.from_first_state(m_advancer.target_advance());

    if (!wait_for_press(env, context, attempt)){
        return false;
    }
    //  Pickup timing starts from here.
    //  Hold the stick down over the B press so the run starts right away.
    WallClock b_time = m_advancer.press_time();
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


BdspAttemptOutcome EggRng::check_outcome(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    EggRng_Descriptor::Stats& stats = env.current_stats<EggRng_Descriptor::Stats>();

    BdspObservedPokemon observed;
    if (!navigate_to_party_summary(env, context, 0)){
        stats.errors++;
        return abandon_attempt(
            env.logger(), TARGET_DISPLAY, "could not reach the hatched " + STRING_POKEMON + "'s summary"
        );
    }
    //  The sound can be missed, so check for the sparkle too.
    bool shiny = false;
    VideoSnapshot page;
    bool shiny_known = read_summary_shiny(env, context, shiny, &page);
    if (shiny_known && shiny){
        attempt.shiny = true;
        attempt.shiny_screenshot = page;
        return shiny_hatched(env, context, attempt);
    }
    read_open_summary(env, context, LANGUAGE, false, shiny_known, observed);
    if (!anything_read(observed)){
        env.log_warning("Could not read the hatched " + STRING_POKEMON + "'s summary.");
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }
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
        //  It is not shiny, which only rules out eggs whose shininess is decided before the pickup.
        observed.shiny_known = egg.pid_known;
        if (consistent_with(egg.pokemon, observed)){
            fits.emplace_back(advance);
        }
    }

    bool target_fits = std::find(fits.begin(), fits.end(), attempt.target_advance) != fits.end();
    bool hit = false;
    if (fits.size() == 1){
        log_advance_offset(env.logger(), attempt.target_advance, fits[0]);
        hit = target_fits;
    }else if (fits.empty()){
        env.log_info("No advance within " + std::to_string(radius) + " of the target makes this egg.",
            COLOR_ORANGE);
    }else{
        std::string list;
        for (uint64_t advance : fits){
            list += (list.empty() ? "" : ", ") + std::to_string(advance);
        }
        env.log_info(std::to_string(fits.size()) + " advances fit what was read (" + list + ").",
            COLOR_ORANGE);
        if (target_fits){
            env.log_info("The target is one of them, so it counts as a hit.", COLOR_BLUE);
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
                env.log_info("It passes the filter anyway, so this one will do. Stopping.", COLOR_BLUE);
                //  Report the egg that hatched, not the target.
                attempt.egg_advance = attempt.egg_advance - attempt.target_advance + fits[0];
                attempt.pickup_aimed = false;
                attempt.aimed = egg_info(SPECIES.slug(), egg, false);
                return BdspAttemptOutcome::Hit;
            }
        }
        return BdspAttemptOutcome::Missed;
    }

    if (attempt.pickup_aimed && attempt.target_shiny){
        if (!shiny_known){
            env.log_warning("The egg step hit, but whether the " + STRING_POKEMON + " is shiny could not be read.");
            stats.errors++;
            return BdspAttemptOutcome::Unverifiable;
        }
        env.log_info("The egg step hit, but the pickup missed: the target was shiny.", COLOR_ORANGE);
        stats.missed++;
        return BdspAttemptOutcome::Missed;
    }

    stats.hits++;
    if (attempt.pickup_aimed){
        env.log_info("The egg step hit. The height and weight cannot be checked here.", COLOR_BLUE);
        attempt.hit_unchecked = true;
    }
    return BdspAttemptOutcome::Hit;
}


BdspAttemptOutcome EggRng::shiny_hatched(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    EggRng_Descriptor::Stats& stats = env.current_stats<EggRng_Descriptor::Stats>();
    stats.shinies++;
    if (attempt.target_shiny){
        stats.hits++;
        env.log_info("A shiny hatched and the target was shiny, so it counts as a hit.", COLOR_BLUE);
    }else{
        stats.missed++;
        env.log_info("A shiny hatched, though the target was not shiny.", COLOR_BLUE);
    }

    if (!attempt.shiny_screenshot){
        attempt.shiny_screenshot = env.console.video().snapshot();
    }
    if (TAKE_VIDEO){
        pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 5000ms);
        context.wait_for_all_requests();
    }
    return BdspAttemptOutcome::Hit;
}


BdspAttemptOutcome EggRng::run_attempt(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt
){
    COLLECTION_DISPLAY.reset();
    TARGET_DISPLAY.reset();
    //  Without a reset since the last egg, advances are still counted from the state shown.
    if (!m_state_kept){
        STATE_DISPLAY.reset();
    }

    if (!prepare_egg_step(env, context, attempt)
        || !take_egg_step(env, context, attempt)
        || !pick_up_egg(env, context, attempt)
    ){
        return abandon_attempt(env.logger(), TARGET_DISPLAY, attempt.failure);
    }
    if (!attempt.pickup_aimed){
        attempt.aimed = egg_info(SPECIES.slug(), attempt.target, false);
    }
    //  The egg is given up to 10 minutes to hatch.
    attempt.shiny = hatch_egg_listening_for_shiny(
        env, context, BIKE_DIRECTION, 10min, attempt.shiny_screenshot
    );
    attempt.hatched = true;
    if (attempt.shiny){
        return shiny_hatched(env, context, attempt);
    }
    return check_outcome(env, context, attempt);
}


void EggRng::notify_outcome(SingleSwitchProgramEnvironment& env, const Attempt& attempt, bool hit){
    if (!hit){
        return;
    }
    //  The seeds and advances aimed at.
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
    if (attempt.shiny){
        const VideoSnapshot& screenshot = attempt.shiny_screenshot;
        send_shiny_notification(
            env, NOTIFICATION_SHINY, "Shiny Egg Hatched",
            std::move(fields), attempt.aimed,
            screenshot ? (ImageViewRGB32)screenshot : ImageViewRGB32()
        );
        return;
    }
    if (attempt.hit_unchecked){
        fields.emplace_back("Note", "The egg step hit. The height and weight were not checked.");
    }
    send_hit_notification(
        env, NOTIFICATION_HIT, "Egg Target Hatched", std::move(fields), attempt.aimed
    );
}


void EggRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    EggRng_Descriptor::Stats& stats = env.current_stats<EggRng_Descriptor::Stats>();

    require_player(env.console, context, BUTTON_B);

    const BdspDaycare daycare = selected_daycare(env.logger());

    m_advancer.reset_run();
    m_state_kept = false;

    std::unique_ptr<Attempt> attempt;
    uint16_t kept = 0;
    uint16_t hits = 0;
    std::string stopped = "Reached the attempt limit.";

    //  The first attempt starts from where the user left the game.
    //  After a hatched egg is kept and the game saved, the next one starts from there too.
    ResetLoopConfig loop;
    loop.max_resets = MAX_RESETS;
    loop.advancer = &m_advancer;
    //  An attempt can start without a reset, so only the resets themselves are counted.
    loop.before_reset = [&]{
        stats.resets++;
        env.update_stats();
    };
    loop.after_attempt = [&](BdspAttemptOutcome outcome, bool& reset){
        bool hit = outcome == BdspAttemptOutcome::Hit;
        notify_outcome(env, *attempt, hit);
        if (hit){
            hits++;
        }

        m_state_kept = false;
        if (attempt->hatched && outcome != BdspAttemptOutcome::Missed){
            keep_hatched_pokemon(env, context, BIKE_DIRECTION, (uint8_t)(BOX_SLOTS_USED + kept));
            kept++;
            reset = false;
            m_state_kept = true;
        }
        env.update_stats();

        if (hits >= HITS_TO_COLLECT){
            stopped = "Collected " + std::to_string(hits) + " hit(s).";
            env.log_info(stopped, COLOR_BLUE);
            return true;
        }
        if (BOX_SLOTS_USED + kept >= 30){
            stopped = "The box is full.";
            env.log_info(stopped, COLOR_ORANGE);
            return true;
        }
        return false;
    };
    std::atomic<uint64_t> attempts(0);
    run_reset_loop(
        env, context, loop, attempts, stats.errors,
        [&]{
            attempt.reset(new Attempt(FILTERS.make_snapshot()));
            attempt->daycare = daycare;
            attempt->tsv = (uint16_t)(TID ^ SID);
            return run_attempt(env, context, *attempt);
        }
    );

    env.update_stats();
    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH, stopped);
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}
}
}
}
