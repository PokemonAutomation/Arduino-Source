/*  BDSP RNG Attempt
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "PokemonBDSP_RngExecution.h"
#include "PokemonBDSP_RngAttempt.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


bool run_reset_loop(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ResetLoopConfig& config,
    std::atomic<uint64_t>& resets, std::atomic<uint64_t>& errors,
    const std::function<BdspAttemptOutcome()>& attempt
){
    auto stop_watching = [&]{
        if (config.chase != nullptr){
            config.chase->stop_watching();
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
            if (config.chase != nullptr){
                config.chase->game_reloaded();
            }
        }

        BdspAttemptOutcome outcome = BdspAttemptOutcome::Abandoned;
        if (started){
            reset = true;
            try{
                outcome = attempt();
            }catch (OperationFailedException& e){
                errors++;
                env.log("Attempt failed: " + e.message(), COLOR_RED);
            }catch (...){
                //  The program is stopping: take the eye boxes off the screen.
                stop_watching();
                throw;
            }
            //  The attempt is over, so take the eye boxes off the screen.
            stop_watching();
        }

        resets++;
        env.update_stats();

        if (outcome == BdspAttemptOutcome::Hit){
            return true;
        }
    }
    env.log("Reached the reset limit.", COLOR_ORANGE);
    return false;
}

BdspAttemptOutcome abandon_attempt(
    Logger& logger, RngTargetDisplay& display, const std::string& reason
){
    logger.log("Abandoning this attempt: " + reason, COLOR_ORANGE);
    display.set_note(reason);
    return BdspAttemptOutcome::Abandoned;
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
            false, &scope
        );
        return hit_advances(hits);
    };
}

bool reach_and_hold(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    TargetChase& chase, const TargetChaseConfig& config, uint64_t span,
    const TargetSearch& search,
    const std::function<void(uint64_t target_advance)>& show_target,
    const std::function<std::string()>& describe_target,
    const std::string& action,
    const std::function<double()>& seconds_left
){
    do{
        if (!chase.reach_target(env, context, config, span, search, seconds_left, show_target)){
            return false;
        }
        if (describe_target){
            env.log(describe_target(), COLOR_BLUE);
        }
        env.log(action + " at advance " + std::to_string(chase.press_advance())
            + ", in " + tostr_default(chase.wait_seconds()) + "s.", COLOR_BLUE);
    }while (!chase.hold_for_press(env, context, config));
    return true;
}

bool press_on_time(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const TargetChase& chase, const std::string& done,
    const std::function<WallClock()>& press
){
    const AdvanceClock& clock = chase.recovery().clock;
    WallClock press_time = chase.press_time();
    if (!wait_until_moment(context, env.logger(), press_time)){
        return false;
    }
    WallClock released = press ? press() : press_timed_a(context);
    env.log(done + " at advance " + std::to_string(chase.press_advance()) + ".", COLOR_BLUE);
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


bool catch_and_read(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug, bool shiny_known,
    BdspObservedPokemon& observed
){
    std::string failure;
    if (!catch_wild(env, context, language, ball_slug, failure)){
        env.log("The " + STRING_POKEMON + " was not caught (" + failure
            + "), so it cannot be checked.", COLOR_ORANGE);
        return false;
    }
    if (!navigate_to_party_summary(env, context, 0)){
        env.log("Could not reach the caught " + STRING_POKEMON + "'s summary.", COLOR_ORANGE);
        return false;
    }
    read_open_summary(env, context, language, false, shiny_known, observed);
    return true;
}

void record_landing(
    Logger& logger, AdvancesCorrection& correction, RngTargetDisplay& display,
    uint64_t target_advance, const BdspHitIdentification& hit,
    uint8_t humanoids, bool clock_trusted, bool auto_correct
){
    log_landing(logger, target_advance, hit.advance);
    if (!clock_trusted){
        logger.log("The clock could not be confirmed before the press, so this landing does not "
            "count toward the correction.", COLOR_ORANGE);
    }else if (correction.record(logger, hit.offset, humanoids, auto_correct)){
        display.set_correction(correction.value());
    }
}

BdspAttemptOutcome judge_landing(
    SingleSwitchProgramEnvironment& env,
    EventNotificationOption& notification, const std::string& title,
    const RngStateDisplay& state,
    std::atomic<uint64_t>& hits, std::atomic<uint64_t>& missed,
    const BdspHitIdentification& hit, const BdspObservedPokemon& observed,
    uint64_t target_advance, const BdspPokemonResult& target,
    const std::function<bool(uint64_t advance, BdspPokemonResult& landed)>& landed_wanted
){
    bool on_target = hit.success && hit.offset == 0;
    if (!hit.success){
        env.log("Could not tell which advance that was: " + hit.failure_reason, COLOR_ORANGE);
        on_target = consistent_with(target, observed);
        env.log(on_target
            ? "What was read matches the target, so it counts as a hit."
            : "What was read is not the target, so it counts as a miss.",
            on_target ? COLOR_BLUE : COLOR_ORANGE
        );
    }
    if (on_target){
        hits++;
        send_hit_notification(env, notification, title, state, target_advance, target.to_string());
        return BdspAttemptOutcome::Hit;
    }
    missed++;

    BdspPokemonResult landed;
    if (hit.success && landed_wanted(hit.advance, landed)){
        env.log("It passes the filter anyway, so this one will do. Stopping.", COLOR_BLUE);
        send_hit_notification(env, notification, title, state, hit.advance, landed.to_string());
        return BdspAttemptOutcome::Hit;
    }
    return BdspAttemptOutcome::Missed;
}


}
}
}
