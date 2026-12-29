/*  BDSP State Reidentifier, Where a Pokemon Blinks
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include "PokemonBDSP_PokemonStateReidentifier.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


double PokemonBlinkModel::advances_per_second() const{
    double pokemon_seconds = (BDSP_POKEMON_BLINK_MIN_SECONDS + BDSP_POKEMON_BLINK_MAX_SECONDS) / 2
        + BDSP_POKEMON_BLINK_OFFSET_SECONDS;
    return humanoids / tick_seconds + pokemon / pokemon_seconds;
}
uint64_t PokemonBlinkModel::extra_rolls_after(uint64_t tick) const{
    uint64_t total = 0;
    for (const PokemonBlinkExtraRolls& extra : extra_rolls){
        if (extra.after_tick == tick){
            total += extra.least;
        }
    }
    return total;
}
const PokemonBlinkExtraRolls* PokemonBlinkModel::unsettled_rolls(uint64_t tick) const{
    for (const PokemonBlinkExtraRolls& extra : extra_rolls){
        if (extra.after_tick == tick && !extra.settled()){
            return &extra;
        }
    }
    return nullptr;
}
bool PokemonBlinkModel::timer_restarts_after(uint64_t tick) const{
    for (const PokemonBlinkExtraRolls& extra : extra_rolls){
        if (extra.after_tick == tick && extra.restarts_timer){
            return true;
        }
    }
    return false;
}

bool PokemonBlinkModel::ticks_shift_after(uint64_t tick) const{
    for (const PokemonBlinkExtraRolls& extra : extra_rolls){
        if (extra.after_tick == tick && extra.shifts_ticks){
            return true;
        }
    }
    return false;
}


namespace{

//  Starts found before the search stops: more than one already means it failed.
const size_t MAX_STARTS = 8;


//  Rolls from the known state, made as they are needed.
class RollSource{
public:
    explicit RollSource(const Xorshift128State& state)
        : m_rng(state)
    {}

    uint32_t operator[](uint64_t index){
        while (m_rolls.size() <= index){
            m_rolls.emplace_back(m_rng.next());
        }
        return m_rolls[(size_t)index];
    }

private:
    Xorshift128 m_rng;
    std::vector<uint32_t> m_rolls;
};


struct TickObservations{
    //  What each eye showed on each tick, besides a BlinkType.
    static constexpr int8_t NOTHING = -1;
    static constexpr int8_t EITHER = 2;     //  a blink, single or double not known
    static constexpr int8_t UNWATCHED = 3;  //  not watched, so anything fits

    std::vector<uint8_t> slots;
    std::vector<std::vector<int8_t>> seen;  //  [eye][tick]
    uint64_t ticks = 0;
    PokemonBlinkWatch pokemon_watch;
};


bool make_observations(
    const PokemonBlinkModel& model,
    const std::vector<PokemonBlinkEye>& eyes,
    uint64_t ticks,
    TickObservations& observations,
    std::string& failure_reason,
    const std::vector<PokemonBlinkUnwatched>& unwatched = {}
){
    observations.slots.clear();
    observations.seen.clear();
    observations.ticks = ticks;
    for (const PokemonBlinkEye& eye : eyes){
        if (eye.slot >= model.humanoids){
            failure_reason = "An eye's slot is not one of the humanoids' slots.";
            return false;
        }
        if (!eye.types.empty() && eye.types.size() != eye.blink_ticks.size()){
            failure_reason = "An eye has a different number of blink types than blinks.";
            return false;
        }
        std::vector<int8_t> seen((size_t)ticks, TickObservations::NOTHING);
        for (size_t c = 0; c < eye.blink_ticks.size(); c++){
            uint64_t tick = eye.blink_ticks[c];
            if (tick >= ticks){
                failure_reason = "A blink comes after the last watched tick.";
                return false;
            }
            if (c > 0 && tick <= eye.blink_ticks[c - 1]){
                failure_reason = "An eye's blinks are not in order, or two share a tick.";
                return false;
            }
            seen[(size_t)tick] = eye.types.empty() ? TickObservations::EITHER : (int8_t)eye.types[c];
        }
        for (const PokemonBlinkUnwatched& span : unwatched){
            for (uint64_t tick = span.first; tick <= span.last && tick < ticks; tick++){
                if (seen[(size_t)tick] == TickObservations::NOTHING){
                    seen[(size_t)tick] = TickObservations::UNWATCHED;
                }
            }
        }
        observations.slots.emplace_back(eye.slot);
        observations.seen.emplace_back(std::move(seen));
    }
    return true;
}


bool check_model(const PokemonBlinkModel& model, std::string& failure_reason){
    if (model.humanoids == 0){
        failure_reason = "There must be at least one humanoid.";
        return false;
    }
    if (model.pokemon > BDSP_MAX_POKEMON){
        failure_reason = "At most " + std::to_string(BDSP_MAX_POKEMON)
            + " blinking Pokemon can be followed.";
        return false;
    }
    if (!(model.tick_seconds > 0)){
        failure_reason = "The tick length must be more than zero.";
        return false;
    }
    return true;
}


//  Whether the drawn Pokemon could have blinked in this order.
//  One that surely blinked before another can't come after it.
bool order_possible(
    const std::array<PokemonBlinkWindow, BDSP_MAX_POKEMON>& windows,
    const std::array<size_t, BDSP_MAX_POKEMON>& order,
    size_t drawn
){
    for (size_t a = 0; a < drawn; a++){
        for (size_t b = a + 1; b < drawn; b++){
            if (windows[order[b]].latest <= windows[order[a]].earliest){
                return false;
            }
        }
    }
    return true;
}


//  Whether the humanoid rolls at "position" fit what the eyes showed on "tick".
bool humanoids_fit(
    RollSource& rolls,
    const TickObservations* observations,
    uint64_t tick,
    uint64_t position
){
    if (observations == nullptr || tick >= observations->ticks){
        return true;
    }
    for (size_t e = 0; e < observations->slots.size(); e++){
        int8_t seen = observations->seen[e][(size_t)tick];
        uint32_t roll = rolls[position + observations->slots[e]];
        bool blinked = humanoid_blinks(roll);
        if (seen == TickObservations::UNWATCHED){
            continue;
        }
        if (seen == TickObservations::NOTHING){
            if (blinked){
                return false;
            }
            continue;
        }
        if (!blinked){
            return false;
        }
        if (seen != TickObservations::EITHER && (int8_t)humanoid_blink_type(roll) != seen){
            return false;
        }
    }
    return true;
}


//  The share of a window before a tick.
//  The tick's time is only known to within "edge_seconds", so the share is averaged over that.
double share_before(const PokemonBlinkWindow& window, double boundary, double edge_seconds){
    double length = window.latest - window.earliest;
    if (!(length > 0)){
        return window.earliest < boundary ? 1 : 0;
    }
    const int POINTS = 5;
    double total = 0;
    for (int c = 0; c < POINTS; c++){
        double at = boundary + edge_seconds * (2.0 * c / (POINTS - 1) - 1);
        total += std::clamp((at - window.earliest) / length, 0.0, 1.0);
    }
    return total / POINTS;
}


//  Where the Pokemon's own blinks were watched, keep only the parts of the guess's new window that fit them.
//  The next blink seen after "after" must be the one the window is for.
//  Each part is added to "out" as its own guess, with its share of the weight.
void add_watched_windows(
    const PokemonBlinkGuess& guess, double after,
    const PokemonBlinkWatch& watch,
    std::vector<PokemonBlinkGuess>& out
){
    //  How far a blink's measured time may be off.
    const double TOLERANCE_SECONDS = 0.1;

    const PokemonBlinkWindow window = guess.windows[0];
    double length = window.latest - window.earliest;
    auto add_part = [&](double earliest, double latest){
        earliest = std::max(earliest, window.earliest);
        latest = std::min(latest, window.latest);
        if (!(latest > earliest)){
            return;
        }
        PokemonBlinkGuess part = guess;
        part.windows[0] = PokemonBlinkWindow{earliest, latest};
        part.weight *= (latest - earliest) / length;
        out.emplace_back(part);
    };

    //  Before the eye was watched, a blink could be missed.
    add_part(window.earliest, watch.from + TOLERANCE_SECONDS);
    auto blink = std::find_if(
        watch.blinks.begin(), watch.blinks.end(),
        [&](double seconds){ return seconds > after; }
    );
    if (blink != watch.blinks.end()){
        add_part(*blink - TOLERANCE_SECONDS, *blink + TOLERANCE_SECONDS);
    }else{
        //  It has not blinked yet.
        add_part(watch.to - TOLERANCE_SECONDS, window.latest);
    }
}


//  Step one guess through its next tick, adding each way that fits to "out".
void step_tick(
    RollSource& rolls,
    const PokemonBlinkModel& model,
    const TickObservations* observations,
    const PokemonBlinkGuess& guess,
    std::vector<PokemonBlinkGuess>& out
){
    uint64_t tick = guess.next_tick;
    double boundary = (double)tick * model.tick_seconds + guess.tick_shift;
    size_t count = guess.pokemon;
    const bool ticks_shift = model.ticks_shift_after(tick);

    //  A Pokemon may blink before this tick, wait until after it, or either when its window crosses the tick.
    //  Nothing blinks before tick 0: a blink just before it is already counted in the start.
    std::array<bool, BDSP_MAX_POKEMON> may_draw{};
    std::array<bool, BDSP_MAX_POKEMON> may_wait{};
    std::array<size_t, BDSP_MAX_POKEMON> undecided{};
    size_t undecided_count = 0;
    for (size_t i = 0; i < count; i++){
        const PokemonBlinkWindow& window = guess.windows[i];
        may_draw[i] = tick > 0 && window.earliest < boundary + model.edge_seconds;
        may_wait[i] = window.latest > boundary - model.edge_seconds;
        if (!may_draw[i] && !may_wait[i]){
            may_draw[i] = true;
        }
        if (may_draw[i] && may_wait[i]){
            undecided[undecided_count++] = i;
        }
    }

    for (uint32_t mask = 0; mask < ((uint32_t)1 << undecided_count); mask++){
        std::array<PokemonBlinkWindow, BDSP_MAX_POKEMON> windows = guess.windows;
        std::array<bool, BDSP_MAX_POKEMON> draws{};
        for (size_t i = 0; i < count; i++){
            draws[i] = may_draw[i] && !may_wait[i];
        }
        //  Each side of the tick keeps only its part of the window, and its share of the weight.
        double weight = guess.weight;
        for (size_t u = 0; u < undecided_count; u++){
            size_t i = undecided[u];
            draws[i] = (mask >> u) & 1;
            double before = share_before(guess.windows[i], boundary, model.edge_seconds);
            weight *= draws[i] ? before : 1 - before;
            if (draws[i]){
                windows[i].latest = std::min(windows[i].latest, boundary + model.edge_seconds);
            }else{
                windows[i].earliest = std::max(windows[i].earliest, boundary - model.edge_seconds);
            }
        }
        if (!(weight > 0)){
            continue;
        }

        std::array<size_t, BDSP_MAX_POKEMON> order{};
        size_t drawn = 0;
        for (size_t i = 0; i < count; i++){
            if (draws[i]){
                order[drawn++] = i;
            }
        }

        //  Pokemon blinking in the same tick roll in the order they blink, which may not be known.
        //  Each order they could blink in is as likely.
        size_t orders = 0;
        do{
            orders += order_possible(windows, order, drawn) ? 1 : 0;
        }while (std::next_permutation(order.begin(), order.begin() + drawn));
        if (orders == 0){
            continue;
        }
        do{
            if (!order_possible(windows, order, drawn)){
                continue;
            }
            PokemonBlinkGuess next = guess;
            next.windows = windows;
            next.weight = weight / (double)orders;
            uint64_t position = guess.next_advance;
            //  Where the Pokemon's eye is watched, its next blink is the first one after this.
            std::optional<double> next_blink_after;
            for (size_t d = 0; d < drawn; d++){
                size_t i = order[d];
                double interval = bdsp_pokemon_blink_interval(rolls[position++]);
                next.windows[i].earliest = windows[i].earliest + interval;
                next.windows[i].latest = windows[i].latest + interval + model.frame_seconds;
                //  Blinks are always more than a second apart, so this skips the blink that just rolled.
                next_blink_after = windows[i].latest + 1;
            }
            if (!humanoids_fit(rolls, observations, tick, position)){
                continue;
            }
            next.next_advance = position + model.humanoids + model.extra_rolls_after(tick);
            next.next_tick = tick + 1;
            //  Once the timer starts over, the next blink can be anywhere up to the longest gap again.
            if (model.timer_restarts_after(tick)){
                for (size_t i = 0; i < count; i++){
                    next.windows[i].earliest = boundary;
                    next.windows[i].latest = boundary + model.tick_seconds + BDSP_POKEMON_BLINK_MAX_SECONDS
                        + BDSP_POKEMON_BLINK_OFFSET_SECONDS + model.edge_seconds + model.frame_seconds;
                    if (ticks_shift){
                        //  The timer can start up to about 2 s late.
                        next.windows[i].latest += 2;
                    }
                }
                next_blink_after = boundary;
            }
            auto add_guess = [&](const PokemonBlinkGuess& added){
                if (next_blink_after && observations != nullptr && observations->pokemon_watch.watched){
                    add_watched_windows(added, *next_blink_after, observations->pokemon_watch, out);
                }else{
                    out.emplace_back(added);
                }
            };
            auto add = [&](const PokemonBlinkGuess& added){
                if (!ticks_shift){
                    add_guess(added);
                    return;
                }
                //  Try shifts spread over a whole tick, each as likely.
                //  They are closer together than "edge_seconds", so none is missed.
                const int SHIFTS = 8;
                for (int s = 0; s < SHIFTS; s++){
                    PokemonBlinkGuess shifted = added;
                    shifted.tick_shift += model.tick_seconds * s / SHIFTS;
                    shifted.weight /= SHIFTS;
                    add_guess(shifted);
                }
            };
            std::sort(next.windows.begin(), next.windows.begin() + count);
            //  When the rolls added here are not settled, follow each count they may be.
            const PokemonBlinkExtraRolls* unsettled = model.unsettled_rolls(tick);
            if (unsettled != nullptr){
                double each = (1 - unsettled->none_chance) / (unsettled->most - unsettled->least + 1);
                for (uint32_t more = 1; more <= unsettled->most - unsettled->least; more++){
                    PokemonBlinkGuess other = next;
                    other.next_advance += more;
                    other.weight *= each;
                    add(other);
                }
                if (unsettled->none_chance > 0){
                    PokemonBlinkGuess other = next;
                    other.next_advance -= unsettled->least;
                    other.weight *= unsettled->none_chance;
                    add(other);
                }
                next.weight *= each;
            }
            add(next);
        }while (std::next_permutation(order.begin(), order.begin() + drawn));
    }
}


//  Guesses in the same place, whatever their weights.
bool guess_same(const PokemonBlinkGuess& a, const PokemonBlinkGuess& b){
    return a.first_advance == b.first_advance && a.next_advance == b.next_advance
        && a.next_tick == b.next_tick && a.pokemon == b.pokemon && a.windows == b.windows
        && a.tick_shift == b.tick_shift;
}
bool guess_less(const PokemonBlinkGuess& a, const PokemonBlinkGuess& b){
    return std::tie(a.first_advance, a.next_advance, a.next_tick, a.pokemon, a.windows, a.tick_shift)
        < std::tie(b.first_advance, b.next_advance, b.next_tick, b.pokemon, b.windows, b.tick_shift);
}


//  The chance that a guess has taken exactly "rolls" rolls at a moment between its last tick and its next.
//  A blink is as likely anywhere in its window.
double chance_of_rolls(const PokemonBlinkGuess& guess, double seconds, uint64_t rolls){
    if (rolls < guess.next_advance || rolls - guess.next_advance > guess.pokemon){
        return 0;
    }
    //  The chance of each number of Pokemon having blinked by then.
    std::array<double, BDSP_MAX_POKEMON + 1> chances{1};
    for (size_t i = 0; i < guess.pokemon; i++){
        double blinked = share_before(guess.windows[i], seconds, 0);
        for (size_t c = i + 1; c > 0; c--){
            chances[c] = chances[c] * (1 - blinked) + chances[c - 1] * blinked;
        }
        chances[0] *= 1 - blinked;
    }
    return chances[(size_t)(rolls - guess.next_advance)];
}


//  Step every guess up to "until_tick".
//  Returns false if there are too many to follow.
bool step_until(
    RollSource& rolls,
    const PokemonBlinkModel& model,
    const TickObservations* observations,
    uint64_t until_tick,
    std::vector<PokemonBlinkGuess>& guesses,
    std::vector<PokemonBlinkGuess>& buffer
){
    while (!guesses.empty()){
        bool stepped = false;
        buffer.clear();
        for (const PokemonBlinkGuess& guess : guesses){
            if (guess.next_tick < until_tick){
                step_tick(rolls, model, observations, guess, buffer);
                stepped = true;
            }else{
                buffer.emplace_back(guess);
            }
        }

        //  Pokemon are interchangeable, so different orders can lead to the same place.
        //  Those are one guess, as likely as all of them together.
        std::sort(buffer.begin(), buffer.end(), guess_less);
        size_t kept = 0;
        for (size_t c = 0; c < buffer.size(); c++){
            if (kept > 0 && guess_same(buffer[kept - 1], buffer[c])){
                buffer[kept - 1].weight += buffer[c].weight;
            }else{
                buffer[kept++] = buffer[c];
            }
        }
        buffer.resize(kept);

        //  Only the weights compared with each other matter.
        //  Scale them so the likeliest is 1, so many splits don't shrink them to nothing.
        double heaviest = 0;
        for (const PokemonBlinkGuess& guess : buffer){
            heaviest = std::max(heaviest, guess.weight);
        }
        if (heaviest > 0){
            for (PokemonBlinkGuess& guess : buffer){
                guess.weight /= heaviest;
            }
        }

        guesses.swap(buffer);
        if (guesses.size() > 20000){
            return false;
        }
        if (!stepped){
            break;
        }
    }
    return true;
}


}  //  namespace


PokemonReidentifyResult reidentify_advances_with_pokemon(const PokemonReidentifyRequest& request){
    PokemonReidentifyResult result;

    const PokemonBlinkModel& model = request.model;
    if (!check_model(model, result.failure_reason)){
        return result;
    }
    if (request.eyes.empty()){
        result.failure_reason = "No eyes were given.";
        return result;
    }
    if (request.ticks == 0){
        result.failure_reason = "No ticks were watched.";
        return result;
    }
    if (request.search_min > request.search_max){
        result.failure_reason = "The search range is empty.";
        return result;
    }

    TickObservations observations;
    if (!make_observations(model, request.eyes, request.ticks, observations, result.failure_reason, request.unwatched)){
        return result;
    }

    if (request.pokemon_watch.watched && model.pokemon != 1){
        result.failure_reason = "A Pokemon's blinks can only be watched when it is the only one.";
        return result;
    }
    observations.pokemon_watch = request.pokemon_watch;

    //  At first a Pokemon's next blink can be anywhere up to its longest gap.
    PokemonBlinkGuess initial;
    initial.pokemon = model.pokemon;
    for (size_t i = 0; i < model.pokemon; i++){
        initial.windows[i].earliest = 0;
        initial.windows[i].latest = BDSP_POKEMON_BLINK_MAX_SECONDS + BDSP_POKEMON_BLINK_OFFSET_SECONDS
            + model.edge_seconds + model.frame_seconds;
    }

    RollSource rolls(request.base_state);
    std::vector<PokemonBlinkGuess> guesses;
    std::vector<PokemonBlinkGuess> buffer;

    for (uint64_t start = request.search_min; start <= request.search_max; start++){
        initial.first_advance = start;
        initial.next_advance = start;
        guesses.clear();
        guesses.emplace_back(initial);

        if (!step_until(rolls, model, &observations, request.ticks, guesses, buffer)){
            result.failure_reason = "The blinks fit too many ways at advance " + std::to_string(start)
                + ". Watch for longer before searching.";
            result.guesses.clear();
            return result;
        }
        if (guesses.empty()){
            continue;
        }

        result.starts_found++;
        result.guesses.insert(result.guesses.end(), guesses.begin(), guesses.end());
        if (result.starts_found >= MAX_STARTS){
            break;
        }
    }

    //  Starts next to each other can end up the same from some tick on:
    //  one has the Pokemon roll an extra time early, while the other's player rolls that advance instead.
    //  No later blink can tell them apart, and they predict the same,
    //  so the latest start is kept.
    if (result.starts_found > 1 && result.starts_found < MAX_STARTS){
        auto future = [&](uint64_t start){
            std::vector<PokemonBlinkGuess> ret;
            for (const PokemonBlinkGuess& guess : result.guesses){
                if (guess.first_advance == start){
                    PokemonBlinkGuess copy = guess;
                    copy.first_advance = 0;
                    copy.weight = 1;
                    ret.emplace_back(copy);
                }
            }
            std::sort(ret.begin(), ret.end(), guess_less);
            ret.erase(std::unique(ret.begin(), ret.end(), guess_same), ret.end());
            return ret;
        };
        uint64_t latest = 0;
        for (const PokemonBlinkGuess& guess : result.guesses){
            latest = std::max(latest, guess.first_advance);
        }
        std::vector<PokemonBlinkGuess> kept = future(latest);
        bool same = true;
        for (const PokemonBlinkGuess& guess : result.guesses){
            std::vector<PokemonBlinkGuess> other = future(guess.first_advance);
            if (other.size() != kept.size() || !std::equal(other.begin(), other.end(), kept.begin(), guess_same)){
                same = false;
                break;
            }
        }
        if (same){
            std::vector<PokemonBlinkGuess> only;
            for (const PokemonBlinkGuess& guess : result.guesses){
                if (guess.first_advance == latest){
                    only.emplace_back(guess);
                }
            }
            result.guesses = std::move(only);
            result.starts_found = 1;
        }
    }

    //  The same can happen with the Pokemon's windows still a little different between the starts.
    //  If the starts are next to each other and all reach the same next advances,
    //  they are the same place, so all their guesses are followed together.
    if (result.starts_found > 1 && result.starts_found < MAX_STARTS){
        uint64_t lowest = UINT64_MAX;
        uint64_t highest = 0;
        std::map<uint64_t, std::set<uint64_t>> reached;
        for (const PokemonBlinkGuess& guess : result.guesses){
            lowest = std::min(lowest, guess.first_advance);
            highest = std::max(highest, guess.first_advance);
            reached[guess.first_advance].insert(guess.next_advance);
        }
        //  Starts at most 3 apart can be the same place, if they reach the same advances.
        bool same = highest - lowest <= 3;
        for (const auto& item : reached){
            if (item.second != reached.begin()->second){
                same = false;
                break;
            }
        }
        if (same){
            result.starts_found = 1;
        }
    }

    if (result.starts_found == 0){
        result.failure_reason = "No position in the search range fits the blinks with "
            + std::to_string(model.pokemon) + " blinking Pokemon.";
        return result;
    }
    if (result.starts_found > 1){
        result.ambiguous = true;
        result.failure_reason = "The blinks fit "
            + (result.starts_found >= MAX_STARTS ? "at least " : std::string())
            + std::to_string(result.starts_found)
            + " positions. Narrow the search range or watch for longer.";
        return result;
    }

    result.success = true;
    return result;
}


bool pick_pokemon_blink_moment(
    const Xorshift128State& base_state,
    const PokemonBlinkModel& model,
    const std::vector<PokemonBlinkGuess>& guesses,
    uint64_t rolls,
    double from_seconds,
    double to_seconds,
    PokemonBlinkMoment& moment,
    double spread_seconds,
    bool allow_unsure
){
    const double STEP_SECONDS = 0.02;
    //  A guess is only sure of its rolls when none can happen this close to the moment.
    const double MARGIN_SECONDS = 0.1;

    moment = PokemonBlinkMoment();
    std::string reason;
    if (!check_model(model, reason) || guesses.empty() || !(to_seconds > from_seconds)){
        return false;
    }

    //  Moments are looked at this far either side of the range too, for the spread.
    double look_from = from_seconds - spread_seconds;
    double look_to = to_seconds + spread_seconds;

    //  Start from the tick the first moment comes after.
    uint64_t tick = look_from < 0 ? 0 : (uint64_t)std::floor(look_from / model.tick_seconds);
    for (const PokemonBlinkGuess& guess : guesses){
        tick = std::max(tick, guess.next_tick == 0 ? 0 : guess.next_tick - 1);
    }

    RollSource source(base_state);
    std::vector<PokemonBlinkGuess> current = guesses;
    std::vector<PokemonBlinkGuess> buffer;
    //  The guesses before "tick" are kept too, for those whose ticks come late.
    if (!step_until(source, model, nullptr, tick, current, buffer)){
        return false;
    }
    std::vector<PokemonBlinkGuess> previous = current;
    if (!step_until(source, model, nullptr, tick + 1, current, buffer)){
        return false;
    }
    auto sum_weights = [](const std::vector<PokemonBlinkGuess>& list){
        double sum = 0;
        for (const PokemonBlinkGuess& guess : list){
            sum += guess.weight;
        }
        return sum;
    };

    //  How many guesses agree at each moment looked at, in order.
    //  Guesses split as they are followed, so they are compared by their share of the weight.
    struct Sample{
        double seconds;
        size_t agreeing;
        size_t guesses;
        double odds;
    };
    std::vector<Sample> samples;
    bool first_sample = true;
    while ((double)tick * model.tick_seconds < look_to){
        //  The guesses have stepped through this tick, so they hold until the next one.
        double tick_start = (double)tick * model.tick_seconds;
        double tick_end = tick_start + model.tick_seconds;
        double start = std::max(tick_start, look_from);
        double end = std::min(tick_end, look_to);
        //  Stepping rescales the weights, so each list is compared by its share.
        double current_sum = sum_weights(current);
        double previous_sum = sum_weights(previous);
        for (double seconds = start; seconds < end; seconds += STEP_SECONDS){
            size_t agreeing = 0;
            size_t considered = 0;
            double agreeing_weight = 0;
            double total_weight = 0;
            uint64_t fewest = UINT64_MAX;
            auto consider = [&](const PokemonBlinkGuess& guess, double last_tick, double weight){
                considered++;
                //  A roll at a tick can come up to the tick's edge allowance either side of it.
                bool near_tick = seconds - last_tick < MARGIN_SECONDS + model.edge_seconds
                    || last_tick + model.tick_seconds - seconds < MARGIN_SECONDS + model.edge_seconds;
                uint64_t taken = guess.next_advance;
                bool sure = !near_tick;
                for (size_t i = 0; i < guess.pokemon; i++){
                    const PokemonBlinkWindow& window = guess.windows[i];
                    if (window.latest + MARGIN_SECONDS <= seconds){
                        taken++;
                    }else if (window.earliest - MARGIN_SECONDS < seconds){
                        sure = false;
                    }
                }
                fewest = std::min(fewest, taken);
                total_weight += weight;
                if (sure && taken == rolls){
                    agreeing++;
                    agreeing_weight += weight;
                }else if (allow_unsure){
                    agreeing_weight += weight * chance_of_rolls(guess, seconds, rolls);
                }
            };
            for (const PokemonBlinkGuess& guess : current){
                double last_tick = tick_start + guess.tick_shift;
                if (seconds >= last_tick){
                    consider(guess, last_tick, guess.weight / current_sum);
                }
            }
            //  Where the ticks come late, this one may not have happened yet.
            for (const PokemonBlinkGuess& guess : previous){
                if (seconds < tick_start + guess.tick_shift){
                    consider(guess, tick_start + guess.tick_shift - model.tick_seconds, guess.weight / previous_sum);
                }
            }
            if (first_sample){
                first_sample = false;
                if (fewest > rolls){
                    moment.passed = true;
                    moment.guesses = current.size();
                    return true;
                }
            }
            double odds = total_weight > 0 ? agreeing_weight / total_weight : 0;
            samples.emplace_back(Sample{seconds, agreeing, considered, odds});
        }

        tick++;
        if ((double)tick * model.tick_seconds >= look_to){
            break;
        }
        previous = current;
        if (!step_until(source, model, nullptr, tick + 1, current, buffer)){
            //  Use the moments up to here.
            break;
        }
        //  Past the wanted roll in every guess: nothing later can agree.
        uint64_t oldest = UINT64_MAX;
        for (const PokemonBlinkGuess& guess : current){
            oldest = std::min(oldest, guess.next_advance);
        }
        for (const PokemonBlinkGuess& guess : previous){
            if (guess.tick_shift > 0){
                oldest = std::min(oldest, guess.next_advance);
            }
        }
        if (oldest > rolls){
            break;
        }
    }

    //  Average the odds over the spread, and only aim within the range asked for.
    if (spread_seconds > 0){
        std::vector<double> spread(samples.size(), 0);
        size_t lo = 0;
        size_t hi = 0;
        double sum = 0;
        for (size_t c = 0; c < samples.size(); c++){
            while (hi < samples.size() && samples[hi].seconds <= samples[c].seconds + spread_seconds + 1e-9){
                sum += samples[hi++].odds;
            }
            while (samples[lo].seconds < samples[c].seconds - spread_seconds - 1e-9){
                sum -= samples[lo++].odds;
            }
            spread[c] = sum / (double)(hi - lo);
        }
        std::vector<Sample> kept;
        for (size_t c = 0; c < samples.size(); c++){
            if (samples[c].seconds >= from_seconds && samples[c].seconds < to_seconds){
                Sample sample = samples[c];
                sample.odds = spread[c];
                kept.emplace_back(sample);
            }
        }
        samples = std::move(kept);
    }

    //  The longest stretch of the best moments, with no gap between them.
    double best = 0;
    for (const Sample& sample : samples){
        best = std::max(best, sample.odds);
    }
    if (best == 0){
        return true;
    }
    auto is_best = [&](const Sample& sample){ return sample.odds >= best - 1e-9; };
    size_t best_start = 0;
    size_t best_length = 0;
    for (size_t c = 0; c < samples.size();){
        if (!is_best(samples[c])){
            c++;
            continue;
        }
        size_t end = c + 1;
        while (end < samples.size() && is_best(samples[end])
            && samples[end].seconds - samples[end - 1].seconds < 1.5 * STEP_SECONDS
        ){
            end++;
        }
        if (end - c > best_length){
            best_start = c;
            best_length = end - c;
        }
        c = end;
    }
    const Sample& first = samples[best_start];
    const Sample& last = samples[best_start + best_length - 1];
    const Sample& middle = samples[best_start + best_length / 2];
    moment.found = true;
    moment.seconds = (first.seconds + last.seconds) / 2;
    moment.agreeing = middle.agreeing;
    moment.guesses = middle.guesses;
    moment.odds = middle.odds;
    return true;
}


}
}
}
