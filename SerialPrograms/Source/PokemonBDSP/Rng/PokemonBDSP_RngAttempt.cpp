/*  BDSP RNG Attempt
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/ShinyDetection/PokemonBDSP_ShinyEncounterDetector.h"
#include "PokemonBDSP/Programs/PokemonBDSP_EncounterHandler.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP_RngDatabases.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


BdspRngStats::BdspRngStats()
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


bool run_reset_loop(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ResetLoopConfig& config,
    std::atomic<uint64_t>& resets, std::atomic<uint64_t>& errors,
    const std::function<BdspAttemptOutcome()>& attempt
){
    auto stop_watching = [&]{
        if (config.advancer != nullptr){
            config.advancer->stop_watching();
        }
    };

    bool reset = config.reset_first;
    for (uint64_t attempts = 0; config.max_resets == 0 || attempts < config.max_resets; attempts++){
        bool started = true;
        if (reset){
            go_home(env.console, context);
            if (config.before_reset){
                config.before_reset();
            }
            started = reset_game_from_home(
                env, env.console, context,
                ConsoleSettings::instance().TOLERATE_SYSTEM_UPDATE_MENU_FAST
            );
            if (config.advancer != nullptr){
                config.advancer->game_reloaded();
            }
        }

        resets++;
        env.update_stats();

        BdspAttemptOutcome outcome = BdspAttemptOutcome::Abandoned;
        if (started){
            reset = true;
            try{
                outcome = attempt();
            }catch (OperationFailedException& e){
                errors++;
                env.log_warning("Attempt failed: " + e.message());
            }catch (...){
                //  The program is stopping: take the eye boxes off the screen.
                stop_watching();
                throw;
            }
            //  The attempt is over, so take the eye boxes off the screen.
            stop_watching();
        }

        env.update_stats();

        if (config.after_attempt){
            if (started && config.after_attempt(outcome, reset)){
                return true;
            }
        }else if (outcome == BdspAttemptOutcome::Hit){
            return true;
        }
    }
    env.log_info("Reached the reset limit.", COLOR_ORANGE);
    return false;
}

BdspAttemptOutcome abandon_attempt(
    Logger& logger, RngTargetDisplay& display, const std::string& reason
){
    logger.warning("Abandoning this attempt: " + reason);
    display.set_note(reason);
    return BdspAttemptOutcome::Abandoned;
}


void ResetClock::set(SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t hour){
    set_clock_hour_from_home(env, context, hour);
    m_set_at = current_time();
}

double ResetClock::seconds_left(double hours, double margin_seconds) const{
    double elapsed = std::chrono::duration<double>(current_time() - m_set_at).count();
    return std::max(hours * 3600 - margin_seconds - elapsed, 0.0);
}


TargetSearch static_target_search(
    const BdspStaticTemplate& pokemon,
    const BdspRngFilterSnapshot& filters,
    CancellableScope& scope,
    uint8_t synchronize_nature
){
    return [pokemon, &filters, &scope, synchronize_nature](const Xorshift128State& state, uint64_t from, uint64_t to){
        BdspStaticSearcher searcher(state, pokemon, 0, synchronize_nature);
        std::vector<BdspRngHit> hits = searcher.scan(
            from, to,
            [&](const BdspPokemonResult& result){ return bdsp_filter_wants(filters, result); },
            MAX_TARGET_MATCHES, &scope
        );
        return hit_advances(hits);
    };
}

bool reach_and_hold(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    TargetAdvancer& advancer, const TargetAdvancerConfig& config, uint64_t span,
    const TargetSearch& search,
    RngTargetDisplay& target_display, const RngStateDisplay& state_display,
    const std::string& label,
    const std::function<std::optional<BdspPokemonDetails>(uint64_t target_advance)>& describe_target,
    const std::string& action,
    const std::function<double()>& seconds_left
){
    std::optional<BdspPokemonDetails> target;
    auto show_target = [&](uint64_t target_advance){
        target = describe_target(target_advance);
        if (target){
            target_display.set_target(*target, state_display.from_first_state(target_advance));
        }
    };
    do{
        if (!advancer.reach_target(env, context, config, span, search, seconds_left, show_target)){
            return false;
        }
        if (target){
            log_target(env.logger(), label, advancer.target_advance(), *target);
        }
        env.log_info(action + " at advance " + std::to_string(advancer.press_advance())
            + ", in " + tostr_default(advancer.wait_seconds()) + "s.", COLOR_BLUE);
    }while (!advancer.hold_for_press(env, context, config));
    return true;
}

bool wait_until_moment(ProControllerContext& context, Logger& logger, WallClock when){
    context.wait_for_all_requests();

    WallClock now = current_time();
    if (when < now){
        double late = std::chrono::duration_cast<std::chrono::duration<double>>(
            now - when
        ).count();
        logger.warning("The press time passed " + tostr_fixed(late, 3) + "s ago.");
        return false;
    }

    Milliseconds wait = std::chrono::duration_cast<Milliseconds>(when - now);
    pbf_wait(context, wait);
    return true;
}


//  Press A now, then twice more right after in case the first press is missed.
//  Returns when the first press was released.
static WallClock press_timed_a(ProControllerContext& context){
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    WallClock released = current_time();
    for (size_t c = 0; c < 2; c++){
        pbf_press_button(context, BUTTON_A, 80ms, 100ms);
    }
    context.wait_for_all_requests();
    return released;
}


double press_at(
    ProControllerContext& context, Logger& logger, WallClock press_time,
    const std::function<WallClock()>& press
){
    if (!wait_until_moment(context, logger, press_time)){
        return -1;
    }
    WallClock released = press ? press() : press_timed_a(context);
    return std::chrono::duration<double>(released - press_time).count();
}

bool press_on_time(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const TargetAdvancer& advancer, const std::string& done,
    const std::function<WallClock()>& press
){
    if (press_at(context, env.logger(), advancer.press_time(), press) < 0){
        return false;
    }
    env.log_info(done + " at advance " + std::to_string(advancer.press_advance()) + ".", COLOR_BLUE);
    return true;
}


bool record_shiny(
    SingleSwitchProgramEnvironment& env, bool shiny, const BdspPokemonResult& target,
    BdspRngStats& stats
){
    if (!shiny){
        return false;
    }
    stats.shinies++;
    if (target.shiny != BdspShiny::None){
        stats.hits++;
    }
    env.update_stats();
    env.log_info("The " + STRING_POKEMON + " is shiny. Stopping.", COLOR_BLUE);
    return true;
}


BattleShinyCheck check_battle_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool wild, std::chrono::seconds timeout, bool use_sound,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& target,
    bool take_video,
    BdspRngStats& stats
){
    DoublesShinyDetection wild_result;
    ShinyDetectionResult own_result;
    detect_shiny_battle(
        env, env.console, context,
        wild_result, own_result,
        error_notification,
        wild ? WILD_POKEMON : YOUR_POKEMON,
        timeout,
        use_sound
    );
    const ShinyDetectionResult& result = wild
        ? static_cast<const ShinyDetectionResult&>(wild_result)
        : own_result;

    BattleShinyCheck check;
    check.known = result.shiny_type != ShinyType::UNKNOWN;
    check.shiny = is_likely_shiny(result.shiny_type);
    if (!record_shiny(env, check.shiny, target.pokemon, stats)){
        return check;
    }
    send_shiny_notification(
        env, shiny_notification, title, std::move(fields), target, result.get_best_screenshot()
    );
    if (take_video){
        PokemonBDSP::take_video(context);
        context.wait_for_all_requests();
    }
    return check;
}


//  In a wild battle, catch the Pokemon, which must not be shiny, and read its summary.
//  "shiny_known" is whether the shiny check could tell that.
//  Returns false if it was not caught or its summary could not be read.
static bool catch_and_read(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug, bool shiny_known,
    BdspObservedPokemon& observed
){
    std::string failure;
    if (!catch_wild(env, context, language, ball_slug, failure)){
        env.log_warning("The " + STRING_POKEMON + " was not caught (" + failure
            + "), so it cannot be checked.");
        return false;
    }
    if (!navigate_to_party_summary(env, context, 0)){
        env.log_warning("Could not reach the caught " + STRING_POKEMON + "'s summary.");
        return false;
    }
    read_open_summary(env, context, language, false, shiny_known, observed);
    if (!anything_read(observed)){
        env.log_warning("Could not read the caught " + STRING_POKEMON + "'s summary.");
        return false;
    }
    return true;
}

std::optional<BdspAttemptOutcome> check_wild_battle(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title, const RngStateDisplay& state,
    uint64_t target_advance, const BdspPokemonDetails& target,
    bool take_video,
    BdspRngStats& stats,
    BdspObservedPokemon& observed
){
    BattleShinyCheck shiny = check_battle_shiny(
        env, context, true, 60s, true,
        error_notification, shiny_notification, title,
        state.notification_fields(target_advance), target,
        take_video, stats
    );
    if (shiny.shiny){
        return BdspAttemptOutcome::Hit;
    }
    if (!catch_and_read(env, context, language, ball_slug, shiny.known, observed)){
        stats.errors++;
        return BdspAttemptOutcome::Unverifiable;
    }
    return std::nullopt;
}

void update_correction(
    Logger& logger, AdvancesCorrection& correction, RngAdvancesCorrectionOption& option,
    uint64_t target_advance, const BdspActualAdvance& actual,
    uint8_t humanoids, bool clock_trusted, bool auto_correct
){
    log_advance_offset(logger, target_advance, actual.advance);
    if (!clock_trusted){
        logger.warning("The clock was not confirmed before the press, so this attempt is left out of the correction.");
    }else if (correction.record(logger, actual.offset, humanoids, auto_correct)){
        int64_t value = std::clamp<int64_t>(correction.value(), option.min_value(), option.max_value());
        if (value != correction.value()){
            logger.warning("The correction is limited to " + std::to_string(value) + ".");
            correction.reset(value);
        }
        option.set((int8_t)value);
    }
}

BdspAttemptOutcome judge_attempt(
    SingleSwitchProgramEnvironment& env,
    EventNotificationOption& notification, const std::string& title,
    const RngStateDisplay& state,
    BdspRngStats& stats,
    const BdspActualAdvance& actual, const BdspObservedPokemon& observed,
    uint64_t target_advance, const BdspPokemonDetails& target,
    const std::function<bool(uint64_t advance, BdspPokemonDetails& made)>& actual_wanted
){
    bool on_target = actual.success && actual.offset == 0;
    if (!actual.success){
        env.log_info("Could not tell which advance that was: " + actual.failure_reason, COLOR_ORANGE);
        on_target = consistent_with(target.pokemon, observed);
        env.log_info(on_target
            ? "What was read matches the target. Counting it as a hit."
            : "What was read is not the target. Counting it as a miss.",
            on_target ? COLOR_BLUE : COLOR_ORANGE
        );
    }
    if (on_target){
        stats.hits++;
        env.update_stats();
        send_hit_notification(env, notification, title, state.notification_fields(target_advance), target);
        return BdspAttemptOutcome::Hit;
    }
    stats.missed++;
    env.update_stats();

    BdspPokemonDetails made;
    if (actual.success && actual_wanted(actual.advance, made)){
        env.log_info("It passes the filters anyway. Stopping.", COLOR_BLUE);
        send_hit_notification(env, notification, title, state.notification_fields(actual.advance), made);
        return BdspAttemptOutcome::Hit;
    }
    return BdspAttemptOutcome::Missed;
}

BdspAttemptOutcome judge_static_attempt(
    SingleSwitchProgramEnvironment& env,
    EventNotificationOption& notification, const std::string& title,
    const RngStateDisplay& state,
    BdspRngStats& stats,
    AdvancesCorrection& correction, RngAdvancesCorrectionOption& correction_option, bool auto_correct,
    const BdspRngFilterSnapshot& filters,
    const StaticAttempt& attempt, BdspObservedPokemon observed
){
    //  The target's species, since the starters share one template.
    const std::string& species = attempt.target.species;
    observed.base_stats = bdsp_species_stats(species).base_stats;
    observed.level = attempt.pokemon.level;

    BdspActualAdvance actual = identify_actual_advance(
        attempt.base_state, attempt.pokemon, attempt.target_advance, attempt.radius,
        observed, attempt.synchronize_nature
    );
    if (actual.success){
        update_correction(
            env.logger(), correction, correction_option, attempt.target_advance, actual,
            attempt.humanoids, attempt.clock_trusted, auto_correct
        );
    }
    return judge_attempt(
        env, notification, title, state, stats,
        actual, observed, attempt.target_advance, attempt.target,
        [&](uint64_t advance, BdspPokemonDetails& made){
            BdspStaticSearcher searcher(attempt.base_state, attempt.pokemon, 0, attempt.synchronize_nature);
            made = BdspPokemonDetails(species, searcher.generate(advance));
            return bdsp_filter_wants(filters, made.pokemon);
        }
    );
}


}
}
}
