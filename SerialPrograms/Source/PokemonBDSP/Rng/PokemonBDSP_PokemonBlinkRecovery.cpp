/*  BDSP Pokemon Blink Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "PokemonBDSP_BlinkRecoveryRecord.h"
#include "PokemonBDSP_PokemonBlinkRecovery.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


WallClock PokemonBlinkRecovery::tick_time(uint64_t tick) const{
    return tick_zero + to_duration((double)tick * model.tick_seconds);
}

uint64_t PokemonBlinkRecovery::lowest_next_advance() const{
    uint64_t ret = UINT64_MAX;
    for (const PokemonBlinkGuess& guess : guesses){
        ret = std::min(ret, guess.next_advance);
    }
    return guesses.empty() ? 0 : ret;
}

uint64_t PokemonBlinkRecovery::highest_next_advance() const{
    uint64_t ret = 0;
    for (const PokemonBlinkGuess& guess : guesses){
        ret = std::max(ret, guess.next_advance);
    }
    return ret;
}

double PokemonBlinkRecovery::advance_estimate(WallClock time) const{
    if (guesses.empty()){
        return 0;
    }
    double total = 0;
    for (const PokemonBlinkGuess& guess : guesses){
        total += (double)guess.next_advance;
    }
    //  The guesses have all stepped through the same ticks.
    double seconds = seconds_between(tick_time(guesses[0].next_tick), time);
    return total / (double)guesses.size() + seconds * model.advances_per_second();
}

uint64_t PokemonBlinkRecovery::tick_after(WallClock time) const{
    if (time <= tick_zero || !(model.tick_seconds > 0)){
        return 0;
    }
    double elapsed = seconds_between(tick_zero, time);
    return (uint64_t)std::ceil(elapsed / model.tick_seconds);
}


bool pokemon_blink_eyes(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    WallClock origin,
    WallClock tick_zero,
    double tick_seconds,
    std::vector<PokemonBlinkEye>& eyes,
    uint64_t& ticks
){
    eyes.clear();
    ticks = 0;
    double zero = seconds_between(origin, tick_zero);
    for (size_t s = 0; s < streams.size(); s++){
        PokemonBlinkEye eye;
        eye.slot = s < slots.size() ? slots[s] : 0;
        for (const BlinkEvent& event : streams[s]){
            double position = (event.seconds - zero) / tick_seconds;
            if (position < -0.5){
                continue;
            }
            uint64_t tick = (uint64_t)std::llround(std::max(position, 0.0));
            if (!eye.blink_ticks.empty() && tick <= eye.blink_ticks.back()){
                return false;
            }
            eye.blink_ticks.emplace_back(tick);
        }
        if (!eye.blink_ticks.empty()){
            ticks = std::max(ticks, eye.blink_ticks.back() + 1);
        }
        eyes.emplace_back(std::move(eye));
    }
    return true;
}

//  The tick length: fits a straight line through each blink's time against its tick number.
//  Every blink counts by where it sits over the whole span, so one more blink barely moves the result.
//  "tick_seconds" is the length so far, used to give each blink its tick number.
static double refine_tick_seconds(const std::vector<std::vector<BlinkEvent>>& streams, double tick_seconds){
    std::vector<double> times;
    for (const std::vector<BlinkEvent>& stream : streams){
        for (const BlinkEvent& event : stream){
            times.emplace_back(event.seconds);
        }
    }
    if (times.size() < 3){
        return tick_seconds;
    }
    double first = *std::min_element(times.begin(), times.end());
    double zero = first;
    double length = tick_seconds;
    for (int pass = 0; pass < 5; pass++){
        std::vector<double> ticks;
        double mean_tick = 0;
        double mean_time = 0;
        for (double t : times){
            ticks.emplace_back(std::round((t - zero) / length));
            mean_tick += ticks.back();
            mean_time += t;
        }
        mean_tick /= (double)times.size();
        mean_time /= (double)times.size();
        double spread = 0;
        double together = 0;
        for (size_t c = 0; c < times.size(); c++){
            spread += (ticks[c] - mean_tick) * (ticks[c] - mean_tick);
            together += (ticks[c] - mean_tick) * (times[c] - mean_time);
        }
        if (spread == 0){
            return tick_seconds;
        }
        length = together / spread;
        zero = mean_time - length * mean_tick;
    }
    //  Blinks too few or too close together can give a length far off. The rough one is kept then.
    if (!(std::abs(length - tick_seconds) < 0.01)){
        return tick_seconds;
    }
    return length;
}


double fit_tick_zero(const std::vector<std::vector<BlinkEvent>>& streams, double tick_seconds){
    double first = 0;
    bool any = false;
    for (const std::vector<BlinkEvent>& stream : streams){
        if (!stream.empty()){
            first = any ? std::min(first, stream[0].seconds) : stream[0].seconds;
            any = true;
        }
    }
    double total = 0;
    size_t count = 0;
    for (const std::vector<BlinkEvent>& stream : streams){
        for (const BlinkEvent& event : stream){
            double offset = event.seconds - first;
            total += offset - std::round(offset / tick_seconds) * tick_seconds;
            count++;
        }
    }
    return count == 0 ? first : first + total / (double)count;
}


PokemonBlinkRecovery reidentify_state_from_pokemon_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const PokemonBlinkModel& model,
    const Xorshift128State& base_state,
    uint64_t search_min,
    uint64_t search_max
){
    PokemonBlinkRecovery ret;
    ret.base_state = base_state;
    ret.model = model;
    ret.search_min = search_min;
    ret.search_max = search_max;
    ret.slots = config.slots.size() == watchers.size()
        ? config.slots
        : std::vector<uint8_t>(watchers.size(), 0);

    if (model.humanoids == 0 || watchers.empty()){
        ret.failure_reason = "there is no humanoid eye to watch";
        return ret;
    }

    WallClock deadline = current_time() + config.pokemon_timeout;

    std::string last_failure;
    bool no_threshold = false;

    ret.record_folder = start_recovery_record(env, watchers);

    BlinkReader reader(env, context, watchers, callbacks, config, {}, &ret.next_nudge);

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = no_threshold
                ? "no blink threshold could be set"
                : last_failure.empty()
                ? "no blinks arrived to place against the known state"
                : last_failure;
            ret.thresholds = reader.thresholds();
            save_pokemon_recovery_record(env, watchers, ret, "failed");
            return ret;
        }
        reader.wait();
        BlinkReader::Status status = reader.read();
        if (status == BlinkReader::Status::NoSamples){
            continue;
        }
        no_threshold = status == BlinkReader::Status::NoThreshold;
        if (no_threshold){
            display.set_note("Determining blink threshold...");
            continue;
        }
        const std::vector<double>& thresholds = reader.thresholds();
        const std::vector<std::vector<BlinkEvent>>& streams = reader.streams();
        WallClock origin = reader.origin();
        reader.log_new_blinks();

        size_t longest = 0;
        size_t events = summarize_streams(streams, longest);
        display.set_progress(events, config.pokemon_min_blinks);

        if (!reader.any_new_blinks()
            || streams[longest].size() < config.pokemon_min_blinks
        ){
            continue;
        }

        TickFit fit = fit_tick_period(streams[longest]);
        if (!(fit.period_seconds > 0)){
            continue;
        }

        WallClock tick_zero = origin + to_duration(fit_tick_zero(streams, fit.period_seconds));

        PokemonReidentifyRequest request;
        request.base_state = base_state;
        request.search_min = search_min;
        request.search_max = search_max;
        request.model = model;
        request.model.tick_seconds = fit.period_seconds;
        if (!pokemon_blink_eyes(streams, ret.slots, origin, tick_zero, fit.period_seconds, request.eyes, request.ticks)){
            last_failure = "two blinks were read on one tick";
            continue;
        }

        PokemonReidentifyResult found = reidentify_advances_with_pokemon(request);
        if (!found.success){
            last_failure = found.failure_reason;
            env.log_debug("Not placed yet: " + found.failure_reason, COLOR_ORANGE);
            //  A misread blink stops every placement from fitting.
            //  Start again from the newest blinks, so an old misread drops out.
            if (!found.ambiguous){
                trim_to_window(watchers, streams, origin, config.pokemon_min_blinks);
            }
            continue;
        }

        ret.success = true;
        ret.model = request.model;
        ret.tick_zero = tick_zero;
        ret.ticks = request.ticks;
        ret.guesses = std::move(found.guesses);
        ret.thresholds = thresholds;
        env.log_debug("Blink thresholds: " + threshold_report(watchers, thresholds) + ".");
        env.log_info(
            "Placed against the known state at advance " + std::to_string(ret.guesses[0].first_advance)
            + ", with " + std::to_string(ret.guesses.size()) + " guess(es) about the Pokemon's timing.",
            COLOR_BLUE
        );
        return ret;
    }
}


//  Leave out blinks read while the eye was not watched.
static void drop_unwatched_blinks(
    std::vector<std::vector<BlinkEvent>>& streams,
    WallClock origin,
    const std::vector<std::pair<WallClock, WallClock>>& unwatched
){
    if (unwatched.empty()){
        return;
    }
    for (std::vector<BlinkEvent>& stream : streams){
        std::vector<BlinkEvent> kept;
        for (const BlinkEvent& event : stream){
            WallClock time = origin + to_duration(event.seconds);
            bool hidden = false;
            for (const std::pair<WallClock, WallClock>& span : unwatched){
                hidden = hidden || (span.first <= time && time <= span.second);
            }
            if (!hidden){
                kept.emplace_back(event);
            }
        }
        stream.swap(kept);
    }
}

//  The ticks within half a tick of a time the eye was not watched.
static std::vector<PokemonBlinkUnwatched> unwatched_ticks(
    const std::vector<std::pair<WallClock, WallClock>>& unwatched,
    WallClock tick_zero, double tick_seconds, uint64_t ticks
){
    std::vector<PokemonBlinkUnwatched> out;
    for (const std::pair<WallClock, WallClock>& span : unwatched){
        double from = seconds_between(tick_zero, span.first) / tick_seconds - 0.5;
        double to = seconds_between(tick_zero, span.second) / tick_seconds + 0.5;
        if (to < 0 || ticks == 0){
            continue;
        }
        PokemonBlinkUnwatched ticks_span;
        ticks_span.first = (uint64_t)std::ceil(std::max(from, 0.0));
        ticks_span.last = std::min<uint64_t>((uint64_t)std::floor(to), ticks - 1);
        if (ticks_span.first <= ticks_span.last){
            out.emplace_back(ticks_span);
        }
    }
    return out;
}


//  Move the blinks from "shift_from" on by how far they are off the ticks on average.
static void shift_blinks_after(
    std::vector<std::vector<BlinkEvent>>& streams,
    double shift_from, double zero_seconds, double tick_seconds
){
    double total = 0;
    size_t count = 0;
    for (const std::vector<BlinkEvent>& stream : streams){
        for (const BlinkEvent& event : stream){
            if (event.seconds >= shift_from){
                double offset = event.seconds - zero_seconds;
                total += offset - std::round(offset / tick_seconds) * tick_seconds;
                count++;
            }
        }
    }
    double shift = count == 0 ? 0 : total / (double)count;
    for (std::vector<BlinkEvent>& stream : streams){
        for (BlinkEvent& event : stream){
            if (event.seconds >= shift_from){
                event.seconds -= shift;
            }
        }
    }
}

//  A misread blink can settle the interaction's rolls on the wrong count.
//  If the blinks stop fitting after that, count them as at first again.
static void recount_interaction(
    SingleSwitchProgramEnvironment& env, const PokemonBlinkRecovery& pokemon_state,
    PokemonReidentifyRequest& request, PokemonReidentifyResult& found
){
    if (pokemon_state.interaction_index >= request.model.extra_rolls.size()){
        return;
    }
    const PokemonBlinkExtraRolls& now = request.model.extra_rolls[pokemon_state.interaction_index];
    const PokemonBlinkExtraRolls& counted = pokemon_state.interaction_counted;
    if (now.least == counted.least && now.most == counted.most && now.none_chance == counted.none_chance){
        return;
    }
    PokemonReidentifyRequest recounted = request;
    recounted.model.extra_rolls[pokemon_state.interaction_index] = counted;
    PokemonReidentifyResult retry = reidentify_advances_with_pokemon(recounted);
    if (!retry.success){
        return;
    }
    env.log_warning("The blinks no longer fit the rolls the interaction added. Counting them again.");
    request = std::move(recounted);
    found = std::move(retry);
}

//  Rolls added by the interaction may be any of a few counts, or none, until the blinks since rule some out.
//  Each count still possible is tried alone, and the counts are narrowed to those that fit.
//  Once only one fits, it is used from then on.
static void settle_extra_rolls(
    SingleSwitchProgramEnvironment& env, PokemonReidentifyRequest& request, PokemonReidentifyResult& found
){
    for (size_t i = 0; i < request.model.extra_rolls.size(); i++){
        PokemonBlinkExtraRolls& added = request.model.extra_rolls[i];
        if (added.settled() || request.ticks <= added.after_tick + 1){
            continue;
        }
        auto fit_alone = [&](uint32_t count){
            PokemonReidentifyRequest alone = request;
            alone.model.extra_rolls[i].settle(count);
            return reidentify_advances_with_pokemon(alone);
        };

        uint32_t lowest = UINT32_MAX;
        uint32_t highest = 0;
        PokemonReidentifyResult lowest_found;
        for (uint32_t count = added.least; count <= added.most; count++){
            PokemonReidentifyResult result = fit_alone(count);
            if (!result.success){
                continue;
            }
            if (lowest == UINT32_MAX){
                lowest = count;
                lowest_found = std::move(result);
            }
            highest = count;
        }
        PokemonReidentifyResult none_found;
        bool none_fits = false;
        if (added.none_chance > 0){
            none_found = fit_alone(0);
            none_fits = none_found.success;
        }

        uint32_t first = added.least;
        if (lowest == UINT32_MAX){
            if (!none_fits){
                continue;
            }
            added.settle(0);
            found = std::move(none_found);
        }else if (lowest == highest && !none_fits){
            added.settle(lowest);
            found = std::move(lowest_found);
        }else{
            bool none_was_possible = added.none_chance > 0;
            if (lowest == added.least && highest == added.most && none_fits == none_was_possible){
                continue;
            }
            added.least = lowest;
            added.most = highest;
            if (!none_fits){
                added.none_chance = 0;
            }
            found = reidentify_advances_with_pokemon(request);
            env.log_debug("The interaction added " + std::to_string(lowest) + " to "
                + std::to_string(highest) + " rolls" + (none_fits ? ", or none." : "."));
        }

        if (added.settled()){
            std::string message = "The interaction added " + std::to_string(added.least) + " roll(s).";
            if (added.least == first){
                env.log_info(message, COLOR_BLUE);
            }else{
                env.log_warning(message);
            }
        }
    }
}


bool follow_state_from_pokemon_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    const BlinkRecoveryConfig& config,
    PokemonBlinkRecovery& pokemon_state,
    WallClock until
){
    if (!pokemon_state.success || pokemon_state.thresholds.size() != watchers.size()){
        pokemon_state.failure_reason = "the state has not been placed where the Pokemon blinks";
        return false;
    }

    size_t guesses_shown = pokemon_state.guesses.size();
    const bool watching_pokemon = pokemon_state.pokemon_watcher < watchers.size();

    BlinkReader reader(
        env, context, watchers, callbacks, config, pokemon_state.thresholds, &pokemon_state.next_nudge
    );

    while (current_time() < until){
        reader.wait(until);
        if (reader.read() != BlinkReader::Status::Ready){
            continue;
        }
        std::vector<std::vector<BlinkEvent>>& streams = reader.streams();
        WallClock origin = reader.origin();
        //  The blinks before and after a shift, such as the camera zooming in for the interaction.
        double shift_from = pokemon_state.shifted_after == WallClock::max()
            ? std::numeric_limits<double>::infinity()
            : seconds_between(origin, pokemon_state.shifted_after);

        //  The Pokemon's own blinks, once each can no longer change.
        std::vector<WallClock> pokemon_blinks;
        WallClock pokemon_watched_to = current_time() - std::chrono::milliseconds(800);
        if (watching_pokemon){
            for (const BlinkEvent& event : streams[pokemon_state.pokemon_watcher]){
                WallClock when = origin + to_duration(event.seconds);
                if (pokemon_state.pokemon_watched_from <= when && when <= pokemon_watched_to){
                    pokemon_blinks.emplace_back(when);
                }
            }
            streams.erase(streams.begin() + (ptrdiff_t)pokemon_state.pokemon_watcher);
        }

        drop_unwatched_blinks(streams, origin, pokemon_state.unwatched);
        if (watching_pokemon){
            if (pokemon_blinks.size() <= pokemon_state.pokemon_blinks_seen){
                continue;
            }
            pokemon_state.pokemon_blinks_seen = pokemon_blinks.size();
            env.log_debug("Pokemon blink " + std::to_string(pokemon_blinks.size()) + ": "
                + tostr_fixed(seconds_between(pokemon_state.tick_zero, pokemon_blinks.back()), 2) + "s after tick 0.");
        }else if (!reader.any_new_blinks()){
            continue;
        }

        std::vector<std::vector<BlinkEvent>> before(streams.size());
        bool any_after = false;
        for (size_t s = 0; s < streams.size(); s++){
            for (const BlinkEvent& event : streams[s]){
                if (event.seconds < shift_from){
                    before[s].emplace_back(event);
                }else{
                    any_after = true;
                }
            }
        }

        //  A small error in the tick length adds up over a long wait, so it is measured again from every blink.
        //  The blinks after a shift are left out, since they are off by a little.
        double tick_seconds = refine_tick_seconds(before, pokemon_state.model.tick_seconds);
        double zero_seconds = fit_tick_zero(before, tick_seconds);
        WallClock tick_zero = origin + to_duration(zero_seconds);

        if (any_after){
            shift_blinks_after(streams, shift_from, zero_seconds, tick_seconds);
        }

        PokemonReidentifyRequest request;
        request.base_state = pokemon_state.base_state;
        request.search_min = UINT64_MAX;
        request.search_max = 0;
        for (const PokemonBlinkGuess& guess : pokemon_state.guesses){
            request.search_min = std::min(request.search_min, guess.first_advance);
            request.search_max = std::max(request.search_max, guess.first_advance);
        }
        request.model = pokemon_state.model;
        request.model.tick_seconds = tick_seconds;
        if (!pokemon_blink_eyes(streams, pokemon_state.slots, origin, tick_zero, tick_seconds, request.eyes, request.ticks)){
            env.log_warning("Two blinks were read on one tick. They are left for now.");
            continue;
        }
        if (watching_pokemon){
            request.pokemon_watch.watched = true;
            request.pokemon_watch.from = seconds_between(tick_zero, pokemon_state.pokemon_watched_from);
            request.pokemon_watch.to = seconds_between(tick_zero, pokemon_watched_to);
            for (WallClock blink : pokemon_blinks){
                request.pokemon_watch.blinks.emplace_back(seconds_between(tick_zero, blink));
            }
            //  Every tick so far has happened, though the player's blinks weren't seen.
            request.ticks = std::max(
                request.ticks, (uint64_t)std::max(request.pokemon_watch.to / tick_seconds, 0.0) + 1
            );
        }
        if (request.ticks <= pokemon_state.ticks){
            continue;
        }
        request.unwatched = unwatched_ticks(pokemon_state.unwatched, tick_zero, tick_seconds, request.ticks);

        PokemonReidentifyResult found = reidentify_advances_with_pokemon(request);

        if (!found.success && !found.ambiguous){
            recount_interaction(env, pokemon_state, request, found);
        }

        if (!found.success){
            pokemon_state.failure_reason = "no guess about the Pokemon's timing fits the blinks (" + found.failure_reason + ")";
            env.log_warning("The state was lost: " + pokemon_state.failure_reason + ".");
            return false;
        }

        settle_extra_rolls(env, request, found);

        pokemon_state.model = request.model;
        pokemon_state.tick_zero = tick_zero;
        pokemon_state.ticks = request.ticks;
        pokemon_state.guesses = std::move(found.guesses);

        if (pokemon_state.guesses.size() != guesses_shown){
            guesses_shown = pokemon_state.guesses.size();
            env.log_info(std::to_string(guesses_shown) + " guess(es) about the Pokemon's timing remain.");
        }
    }
    return true;
}


void save_pokemon_recovery_record(
    SingleSwitchProgramEnvironment& env,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const PokemonBlinkRecovery& pokemon_state,
    const std::string& outcome
){
    if (pokemon_state.record_folder.empty()){
        return;
    }

    RecoveryTrace trace;
    std::vector<std::vector<BlinkMatchSample>> matches;
    WallClock origin = WallClock::max();
    for (const std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        matches.emplace_back(watcher->samples());
        if (!matches.back().empty()){
            origin = std::min(origin, matches.back()[0].timestamp);
        }
    }
    if (origin != WallClock::max() && pokemon_state.thresholds.size() == watchers.size()){
        trace.streams = build_blink_streams(matches, pokemon_state.thresholds, origin);
        trace.origin = origin;
    }
    trace.thresholds = pokemon_state.thresholds;
    trace.period_seconds = pokemon_state.model.tick_seconds;

    auto epoch_ms = [](WallClock time){
        return std::to_string(
            std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count()
        );
    };
    std::vector<std::pair<std::string, std::string>> extra{
        {"pokemon", std::to_string(pokemon_state.model.pokemon)},
        {"search_min", std::to_string(pokemon_state.search_min)},
        {"search_max", std::to_string(pokemon_state.search_max)},
        {"guesses", std::to_string(pokemon_state.guesses.size())},
    };
    //  Rolls added by the interaction, and when the eye was not watched.
    std::string added;
    for (const PokemonBlinkExtraRolls& rolls : pokemon_state.model.extra_rolls){
        //  A "+" marks a count the blinks had not settled, which may be more, up to the number after it.
        //  A "|0" marks that none at all was still possible.
        added += (added.empty() ? "" : ",") + std::to_string(rolls.after_tick) + ":" + std::to_string(rolls.least)
            + (rolls.most > rolls.least ? "+" + std::to_string(rolls.most - rolls.least) : "")
            + (rolls.none_chance > 0 ? "|0" : "")
            //  An "s" marks that the ticks shifted here.
            + (rolls.shifts_ticks ? "s" : "");
    }
    if (!added.empty()){
        extra.emplace_back("extra_rolls", added);
    }
    std::string unwatched;
    for (const std::pair<WallClock, WallClock>& span : pokemon_state.unwatched){
        unwatched += (unwatched.empty() ? "" : ",") + epoch_ms(span.first) + "-" + epoch_ms(span.second);
    }
    if (!unwatched.empty()){
        extra.emplace_back("unwatched_epoch_ms", unwatched);
    }
    if (pokemon_state.success){
        extra.emplace_back("tick_zero_epoch_ms", epoch_ms(pokemon_state.tick_zero));
        extra.emplace_back("tick_seconds", tostr_fixed(pokemon_state.model.tick_seconds, 6));
        extra.emplace_back("ticks", std::to_string(pokemon_state.ticks));
        if (!pokemon_state.guesses.empty()){
            extra.emplace_back("first_advance", std::to_string(pokemon_state.guesses[0].first_advance));
        }
    }

    write_recovery_record(
        env, pokemon_state.record_folder, watchers, pokemon_state.model.humanoids, trace, outcome,
        pokemon_state.failure_reason, "base", pokemon_state.base_state, pokemon_state.slots, extra
    );
}


}
}
}
