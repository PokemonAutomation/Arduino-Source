/*  BDSP Blink Hold
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "PokemonBDSP_StateReidentifier.h"
#include "PokemonBDSP_BlinkHold.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  The last few blinks of a stream.
struct BlinkChain{
    std::vector<uint32_t> intervals;    //  ticks between blinks
    uint64_t span_ticks = 0;            //  from the first blink to the last
    WallClock first_time;
    WallClock newest_time;              //  the last blink, as measured
    WallClock last_time;                //  the last blink, averaged over all of them
};

//  False if there are too few blinks, or two of them share a tick.
static bool last_blink_chain(
    const std::vector<BlinkEvent>& stream, size_t blinks, double tick_seconds,
    WallClock origin, BlinkChain& chain
){
    if (blinks < 2 || stream.size() < blinks){
        return false;
    }
    size_t first = stream.size() - blinks;

    auto time_of = [&](double seconds){
        return origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(seconds)
        );
    };

    chain = BlinkChain();
    for (size_t c = first + 1; c < stream.size(); c++){
        double gap = (stream[c].seconds - stream[c - 1].seconds) / tick_seconds;
        long long ticks = std::llround(gap);
        if (ticks < 1){
            //  Two events on one tick means the grouping is wrong
            return false;
        }
        chain.intervals.emplace_back((uint32_t)ticks);
        chain.span_ticks += (uint64_t)ticks;
    }

    double ticks_to_last = (double)chain.span_ticks;
    double sum_seconds = stream[first].seconds + ticks_to_last * tick_seconds;
    for (size_t c = first + 1; c < stream.size(); c++){
        ticks_to_last -= chain.intervals[c - first - 1];
        sum_seconds += stream[c].seconds + ticks_to_last * tick_seconds;
    }
    chain.first_time = time_of(stream[first].seconds);
    chain.newest_time = time_of(stream.back().seconds);
    chain.last_time = time_of(sum_seconds / (double)blinks);
    return true;
}


enum class ReanchorResult{
    Anchored,
    Inconclusive,   //  not enough blinks, or they fit several places
    Mismatch,       //  the blinks don't fit the clock
};

//  re-derive the newest blink's advance from the recovered state
static ReanchorResult reanchor_absolute(
    const BlinkRecovery& recovery,
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    const BlinkRecoveryConfig& config,
    AdvanceClock& clock,
    Logger& logger
){
    BlinkChain chain;
    if (recovery.anchor_stream >= streams.size() || !last_blink_chain(
        streams[recovery.anchor_stream], config.reanchor_blinks, clock.tick_seconds, origin, chain
    )){
        return ReanchorResult::Inconclusive;
    }

    ReidentifyRequest request;
    request.base_state = recovery.state;
    request.humanoids = clock.humanoids;
    request.method = ReidentifyMethod::Intervals;
    request.intervals = chain.intervals;

    uint64_t estimate = clock.advance_at(chain.first_time);
    request.search_min = estimate > config.reanchor_search_radius
        ? estimate - config.reanchor_search_radius
        : 0;
    request.search_max = estimate + config.reanchor_search_radius;

    ReidentifyResult result = reidentify_advances(request);
    if (!result.success){
        return result.ambiguous ? ReanchorResult::Inconclusive : ReanchorResult::Mismatch;
    }

    //  The watched eye always rolls at the same place in each tick.
    //  Anywhere else, the state moved, or the blinks fit another character's rolls.
    if (clock.humanoids > 1
        && result.advances_to_last_blink % clock.humanoids != clock.anchor_advance % clock.humanoids
    ){
        return ReanchorResult::Mismatch;
    }

    //  How far the clock had drifted
    double drift_seconds = std::chrono::duration_cast<std::chrono::duration<double>>(
        chain.last_time - clock.time_of_advance(result.advances_to_last_blink)
    ).count();

    //  the clock drifts by well under a tenth of a second between re-anchors
    if (std::abs(drift_seconds) > config.max_reanchor_drift_seconds){
        return ReanchorResult::Mismatch;
    }

    clock.anchor_advance = result.advances_to_last_blink;
    clock.anchor_time = chain.last_time;

    std::string note = "Re-anchored at advance " + std::to_string(clock.anchor_advance)
        + ", " + tostr_fixed(drift_seconds, 3) + "s off the previous estimate.";
    logger.log(note, std::abs(drift_seconds) >= 0.1 ? COLOR_ORANGE : COLOR_BLUE);
    return ReanchorResult::Anchored;
}


//  Where the newest blinks put the state, when they don't fit the clock.
struct MovedState{
    int64_t shift = 0;      //  advances past where the clock puts it
    uint64_t advance = 0;   //  of the newest blink
    WallClock time;         //  of the newest blink, averaged over the chain
    WallClock newest;       //  of the newest blink, as measured
};

//  Look for the state at any place in the tick, close to where the clock puts it.
//  Extra advances don't move the ticks in time, so the blinks must still fall on the clock's ticks.
static bool find_moved_state(
    const BlinkRecovery& recovery,
    const std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    const BlinkRecoveryConfig& config,
    MovedState& moved
){
    const AdvanceClock& clock = recovery.clock;
    BlinkChain chain;
    if (recovery.anchor_stream >= streams.size() || !last_blink_chain(
        streams[recovery.anchor_stream], config.moved_blinks, clock.tick_seconds, origin, chain
    )){
        return false;
    }

    double ticks_since_anchor = std::chrono::duration_cast<std::chrono::duration<double>>(
        chain.last_time - clock.anchor_time
    ).count() / clock.tick_seconds;
    long long ticks = std::llround(ticks_since_anchor);
    double off_seconds = (ticks_since_anchor - (double)ticks) * clock.tick_seconds;
    if (std::abs(off_seconds) > config.max_reanchor_drift_seconds){
        return false;
    }

    //  Where the clock puts the chain's blinks.
    int64_t humanoids = clock.humanoids;
    int64_t expected_last = (int64_t)clock.anchor_advance + (int64_t)ticks * humanoids;
    int64_t expected_first = expected_last - (int64_t)chain.span_ticks * humanoids;
    int64_t radius = (int64_t)config.moved_search_radius;
    if (expected_first < 0){
        return false;
    }

    ReidentifyRequest request;
    request.base_state = recovery.state;
    request.humanoids = clock.humanoids;
    request.method = ReidentifyMethod::Intervals;
    request.intervals = chain.intervals;
    request.search_min = (uint64_t)std::max<int64_t>(0, expected_first - radius);
    request.search_max = (uint64_t)(expected_first + radius);
    ReidentifyResult result = reidentify_advances(request);
    if (!result.success){
        return false;
    }

    moved.shift = (int64_t)result.advances_to_last_blink - expected_last;
    moved.advance = result.advances_to_last_blink;
    moved.time = chain.last_time;
    moved.newest = chain.newest_time;
    return true;
}

//  Renumber the state so that ticks start on a multiple of the humanoid count again.
//  Returns where the new numbering starts, counted in the old numbering.
static uint64_t apply_moved_state(BlinkRecovery& recovery, const MovedState& moved){
    int64_t humanoids = recovery.clock.humanoids;
    uint64_t new_base = (uint64_t)((moved.shift % humanoids + humanoids) % humanoids);

    Xorshift128 rng(recovery.state);
    rng.advance(new_base);
    recovery.state = rng.state();
    recovery.clock.anchor_advance = moved.advance - new_base;
    recovery.clock.anchor_time = moved.time;
    return new_base;
}


HoldResult hold_and_reanchor(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkRecovery& recovery,
    const BlinkRecoveryConfig& config,
    uint64_t press_advance,
    double lead_seconds,
    RngStateDisplay& display
){
    AdvanceClock& clock = recovery.clock;

    //  Set while the blinks don't fit the clock.
    bool mismatched = false;
    //  A new place for the state, until a later blink agrees with it.
    bool have_pending = false;
    MovedState pending;
    WallClock next_reanchor = current_time();

    BlinkReader reader(env, context, watchers, callbacks, config, recovery.thresholds);

    while (true){
        //  Recomputed every pass, because re-anchoring is exactly what changes it.
        WallClock leave_at = clock.time_of_advance(press_advance)
            - std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(lead_seconds)
            );
        //  the press is timed off this anchor, so this is the most valuable check
        bool leaving = current_time() >= leave_at;
        if (!leaving){
            reader.wait(std::min(leave_at, next_reanchor));
        }

        if (!leaving && current_time() < next_reanchor){
            continue;
        }

        if (reader.read() == BlinkReader::Status::Ready){
            WallClock keep_from = current_time() - config.blink_retention;
            for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
                watcher->discard_before(keep_from);
            }
            const std::vector<std::vector<BlinkEvent>>& streams = reader.streams();
            WallClock origin = reader.origin();
            reader.log_new_blinks();
            switch (reanchor_absolute(recovery, streams, origin, config, clock, env.logger())){
            case ReanchorResult::Anchored:
                display.set_advances(clock.anchor_advance);
                mismatched = false;
                have_pending = false;
                break;
            case ReanchorResult::Inconclusive:
                break;
            case ReanchorResult::Mismatch:
                if (!mismatched){
                    env.log("The newest blinks don't fit the clock. Checking whether the state moved.", COLOR_ORANGE);
                }
                mismatched = true;
                break;
            }

            if (mismatched){
                MovedState found;
                if (!find_moved_state(recovery, streams, origin, config, found) || found.shift == 0){
                    have_pending = false;
                }else if (!have_pending || found.shift != pending.shift){
                    env.log("The state may have moved by " + std::to_string(found.shift) + " advance(s).",
                        COLOR_ORANGE);
                    have_pending = true;
                    pending = found;
                }else if (found.newest - pending.newest > 500ms){
                    //  A later blink agrees.
                    HoldResult result;
                    result.outcome = HoldOutcome::StateMoved;
                    result.new_base = apply_moved_state(recovery, found);
                    env.log("The state moved by " + std::to_string(found.shift) + " advance(s).", COLOR_ORANGE);
                    return result;
                }
            }
        }
        next_reanchor = current_time()
            + (mismatched ? config.moved_check_interval : config.reanchor_interval);

        if (!leaving){
            continue;
        }
        if (current_time() < clock.time_of_advance(press_advance)
            - std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(lead_seconds)
            )
        ){
            continue;
        }

        HoldResult result;
        if (mismatched){
            env.log("The newest blinks still don't fit the clock. Using the last good re-anchor.", COLOR_ORANGE);
            result.outcome = HoldOutcome::ReadyUnconfirmed;
        }
        return result;
    }
}


}
}
}
