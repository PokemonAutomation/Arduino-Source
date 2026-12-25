/*  BDSP Blink Extraction
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include "Common/Cpp/Time.h"
#include "PokemonBDSP_BlinkExtraction.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Where the watcher sits when the eye is open: the median match.
static double blink_resting_match(const std::vector<BlinkMatchSample>& samples){
    if (samples.empty()){
        return 0.0;
    }
    std::vector<double> sorted;
    sorted.reserve(samples.size());
    for (const BlinkMatchSample& sample : samples){
        sorted.emplace_back(sample.match);
    }
    std::sort(sorted.begin(), sorted.end());
    return sorted[sorted.size() / 2];
}

//  Resting level at each sample, linearly interpolated between blocks of samples
static std::vector<double> local_resting_levels(const std::vector<BlinkMatchSample>& samples){
    std::vector<double> levels(samples.size(), 0.0);
    if (samples.empty()){
        return levels;
    }
    auto seconds_of = [&](size_t i){
        return std::chrono::duration_cast<std::chrono::duration<double>>(
            samples[i].timestamp - samples[0].timestamp
        ).count();
    };
    double span = seconds_of(samples.size() - 1);
    //  Blocks of 10 seconds, so gradual lighting changes (e.g. sunset) do not ruin the template.
    size_t blocks = (size_t)(span / 10.0);
    if (blocks < 2){
        std::fill(levels.begin(), levels.end(), blink_resting_match(samples));
        return levels;
    }
    double block_seconds = span / (double)blocks;

    std::vector<double> centres;
    std::vector<double> medians;
    size_t start = 0;
    for (size_t b = 0; b < blocks; b++){
        double end_seconds = (double)(b + 1) * block_seconds;
        size_t end = start;
        std::vector<double> values;
        while (end < samples.size() && (b + 1 == blocks || seconds_of(end) < end_seconds)){
            values.emplace_back(samples[end].match);
            end++;
        }
        if (!values.empty()){
            std::sort(values.begin(), values.end());
            centres.emplace_back(((double)b + 0.5) * block_seconds);
            medians.emplace_back(values[values.size() / 2]);
        }
        start = end;
    }
    if (medians.empty()){
        std::fill(levels.begin(), levels.end(), blink_resting_match(samples));
        return levels;
    }

    size_t k = 0;
    for (size_t i = 0; i < samples.size(); i++){
        double t = seconds_of(i);
        while (k + 1 < centres.size() && centres[k + 1] <= t){
            k++;
        }
        if (t <= centres[0]){
            levels[i] = medians[0];
        }else if (k + 1 >= centres.size()){
            levels[i] = medians.back();
        }else{
            double f = (t - centres[k]) / (centres[k + 1] - centres[k]);
            levels[i] = medians[k] + (medians[k + 1] - medians[k]) * f;
        }
    }
    return levels;
}

//  The resting level, found separately on each side of a long gap in the samples.
//  The eye may be watched again in a new box after a gap, such as after interacting with a Pokemon,
//  and its match level there can differ from before.
static std::vector<double> resting_levels_by_stretch(const std::vector<BlinkMatchSample>& samples){
    const WallDuration longest_gap = std::chrono::seconds(3);
    std::vector<double> levels;
    levels.reserve(samples.size());
    size_t start = 0;
    for (size_t i = 1; i <= samples.size(); i++){
        if (i < samples.size() && samples[i].timestamp - samples[i - 1].timestamp <= longest_gap){
            continue;
        }
        std::vector<BlinkMatchSample> stretch(samples.begin() + (ptrdiff_t)start, samples.begin() + (ptrdiff_t)i);
        std::vector<double> stretch_levels = local_resting_levels(stretch);
        levels.insert(levels.end(), stretch_levels.begin(), stretch_levels.end());
        start = i;
    }
    return levels;
}

static std::vector<double> blink_depths(const std::vector<BlinkMatchSample>& samples){
    std::vector<double> resting = resting_levels_by_stretch(samples);

    std::vector<double> depths;
    depths.reserve(samples.size());
    for (size_t i = 0; i < samples.size(); i++){
        if (resting[i] <= 0){
            depths.emplace_back(0.0);
            continue;
        }
        double depth = (resting[i] - samples[i].match) / resting[i];
        depths.emplace_back(depth < 0 ? 0.0 : (depth > 1 ? 1.0 : depth));
    }
    return depths;
}

double blink_threshold(
    const std::vector<BlinkMatchSample>& samples,
    BlinkThresholdStats* stats
){
    if (stats != nullptr){
        *stats = BlinkThresholdStats();
    }
    if (samples.size() < 2){
        return -1;
    }
    std::vector<double> depths = blink_depths(samples);

    std::vector<double> sorted = depths;
    std::sort(sorted.begin(), sorted.end());
    //  Most frames show the open eye, so 90% of frames are still noise.
    double noise = sorted[(size_t)((double)(sorted.size() - 1) * 0.90)];
    //  Dips are first found with a low threshold: 4 times the noise, and at least 0.04.
    double threshold = std::max(4.0 * noise, 0.04);

    //  The deepest point of each dip below the threshold.
    std::vector<double> peaks;
    WallClock last_start = WallClock::min();
    bool shut = false;
    for (size_t i = 0; i < depths.size(); i++){
        if (depths[i] <= threshold){
            shut = false;
            continue;
        }
        if (!shut){
            shut = true;
            //  Dips starting within 0.15s are one closure (a blink and its reopening).
            bool same_dip = !peaks.empty()
                && samples[i].timestamp - last_start
                    < std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(0.15));
            if (!same_dip){
                last_start = samples[i].timestamp;
                peaks.emplace_back(depths[i]);
                continue;
            }
        }
        peaks.back() = std::max(peaks.back(), depths[i]);
    }
    if (stats != nullptr){
        stats->noise = noise;
        stats->threshold = threshold;
        stats->deepest = sorted.back();
        stats->dips = peaks.size();
    }
    //  5 dips are needed before the typical depth is trusted.
    if (peaks.size() < 5){
        return -1;
    }

    std::sort(peaks.begin(), peaks.end());
    double typical = peaks[peaks.size() / 2];
    if (stats != nullptr){
        stats->typical_depth = typical;
    }
    //  Half the typical blink depth.
    return 0.5 * typical;
}


std::vector<Blink> extract_blinks(
    const std::vector<BlinkMatchSample>& samples, double threshold, WallClock origin_time
){
    std::vector<Blink> blinks;
    if (samples.size() < 2 || threshold <= 0){
        return blinks;
    }
    std::vector<double> depths = blink_depths(samples);
    if (origin_time == WallClock::min()){
        origin_time = samples[0].timestamp;
    }
    double origin = std::chrono::duration_cast<std::chrono::duration<double>>(
        origin_time.time_since_epoch()
    ).count();

    size_t start = 0;
    bool shut = false;
    for (size_t c = 0; c <= depths.size(); c++){
        bool now_shut = c < depths.size() && depths[c] > threshold;
        if (now_shut && !shut){
            shut = true;
            start = c;
            continue;
        }
        if (now_shut || !shut){
            continue;
        }
        shut = false;

        //  An eye shut for this long was covered by something, not blinking.
        double shut_seconds = std::chrono::duration_cast<std::chrono::duration<double>>(
            samples[std::min(c, samples.size() - 1)].timestamp - samples[start].timestamp
        ).count();
        if (shut_seconds > 1.0){
            continue;
        }

        size_t from = start >= 2 ? start - 2 : 0;
        size_t to = std::min(c + 2, depths.size());
        double weight = 0;
        double weighted_time = 0;
        double peak = 0;
        for (size_t i = from; i < to; i++){
            double seconds = std::chrono::duration_cast<std::chrono::duration<double>>(
                samples[i].timestamp.time_since_epoch()
            ).count() - origin;
            weight += depths[i];
            weighted_time += depths[i] * seconds;
            peak = std::max(peak, depths[i]);
        }
        if (weight <= 0){
            continue;
        }
        Blink blink;
        blink.seconds = weighted_time / weight;
        blink.depth = peak;
        blink.frames = c - start;
        blinks.emplace_back(blink);
    }
    return blinks;
}


std::vector<BlinkEvent> group_blinks(
    const std::vector<Blink>& raw_blinks, double double_blink_seconds, double same_blink_seconds
){
    //  Rejoin dips broken in two by noise before pairing doubles.
    std::vector<Blink> blinks;
    blinks.reserve(raw_blinks.size());
    for (const Blink& blink : raw_blinks){
        if (!blinks.empty() && blink.seconds - blinks.back().seconds < same_blink_seconds){
            Blink& joined = blinks.back();
            joined.depth = std::max(joined.depth, blink.depth);
            joined.frames += blink.frames;
            continue;
        }
        blinks.emplace_back(blink);
    }

    std::vector<BlinkEvent> events;
    size_t c = 0;
    while (c < blinks.size()){
        BlinkEvent event;
        event.seconds = blinks[c].seconds;
        if (c + 1 < blinks.size()
            && blinks[c + 1].seconds - blinks[c].seconds < double_blink_seconds
        ){
            event.type = BlinkType::Double;
            c += 2;
        }else{
            event.type = BlinkType::Single;
            c += 1;
        }
        events.emplace_back(event);
    }
    return events;
}


TickFit fit_tick_period(
    const std::vector<BlinkEvent>& events, double lowest_seconds, double highest_seconds
){
    TickFit fit;
    if (events.size() < 3){
        return fit;
    }
    std::vector<double> gaps;
    gaps.reserve(events.size() - 1);
    for (size_t c = 1; c < events.size(); c++){
        gaps.emplace_back(events[c].seconds - events[c - 1].seconds);
    }

    const size_t STEPS = 400;
    for (size_t c = 0; c <= STEPS; c++){
        double period = lowest_seconds + (highest_seconds - lowest_seconds) * (double)c / (double)STEPS;
        double total = 0;
        double worst = 0;
        for (double gap : gaps){
            double ticks = gap / period;
            double error = std::abs(ticks - std::round(ticks));
            total += error * error;
            worst = std::max(worst, error);
        }
        double rms = std::sqrt(total / (double)gaps.size());
        if (fit.period_seconds == 0 || rms < fit.rms_ticks){
            fit.period_seconds = period;
            fit.rms_ticks = rms;
            fit.worst_ticks = worst;
        }
    }
    return fit;
}


static std::vector<uint64_t> assign_tick_indices(
    const std::vector<BlinkEvent>& events,
    double period_seconds,
    double origin_seconds,
    double& phase_ticks
){
    phase_ticks = 0;
    std::vector<uint64_t> ticks;
    if (events.empty() || !(period_seconds > 0)){
        return ticks;
    }

    std::vector<double> deviations;
    deviations.reserve(events.size());
    for (const BlinkEvent& event : events){
        double position = (event.seconds - origin_seconds) / period_seconds;
        deviations.emplace_back(position - std::round(position));
    }
    std::vector<double> sorted = deviations;
    std::sort(sorted.begin(), sorted.end());
    phase_ticks = sorted[sorted.size() / 2];

    ticks.reserve(events.size());
    for (const BlinkEvent& event : events){
        double position = (event.seconds - origin_seconds) / period_seconds - phase_ticks;
        long long index = (long long)std::llround(position);
        ticks.emplace_back(index < 0 ? 0 : (uint64_t)index);
    }
    return ticks;
}


bool blink_intervals(
    const std::vector<BlinkEvent>& stream,
    size_t first,
    double period_seconds,
    std::vector<uint32_t>& intervals
){
    intervals.clear();
    if (first + 1 >= stream.size() || !(period_seconds > 0)){
        return false;
    }

    std::vector<BlinkEvent> chain(stream.begin() + (ptrdiff_t)first, stream.end());
    double phase = 0;
    std::vector<uint64_t> ticks =
        assign_tick_indices(chain, period_seconds, chain[0].seconds, phase);
    if (ticks.size() != chain.size()){
        return false;
    }

    intervals.reserve(ticks.size() - 1);
    for (size_t c = 1; c < ticks.size(); c++){
        if (ticks[c] <= ticks[c - 1]){
            return false;
        }
        intervals.emplace_back((uint32_t)(ticks[c] - ticks[c - 1]));
    }
    return true;
}


static uint8_t lowest_slot(const std::vector<uint8_t>& slots){
    uint8_t lowest = slots[0];
    for (uint8_t slot : slots){
        lowest = std::min(lowest, slot);
    }
    return lowest;
}

static bool check_slots(
    const std::vector<uint8_t>& slots, uint8_t humanoids, std::string& failure_reason
){
    if (humanoids == 0){
        failure_reason = "There must be at least one humanoid rolling per tick.";
        return false;
    }
    if (slots.size() > (size_t)humanoids){
        failure_reason = "More watchers (" + std::to_string(slots.size())
            + ") than humanoids (" + std::to_string(humanoids) + ").";
        return false;
    }
    for (size_t a = 0; a < slots.size(); a++){
        if (slots[a] >= humanoids){
            failure_reason = "A watcher was placed on slot " + std::to_string(slots[a])
                + ", which is outside a humanoid count of " + std::to_string(humanoids) + ".";
            return false;
        }
        for (size_t b = a + 1; b < slots.size(); b++){
            if (slots[a] == slots[b]){
                failure_reason = "Two watchers were placed on slot "
                    + std::to_string(slots[a]) + ".";
                return false;
            }
        }
    }
    return true;
}


bool build_samples(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    uint8_t humanoids,
    double period_seconds,
    std::vector<BlinkSample>& samples,
    std::string& failure_reason
){
    samples.clear();
    if (streams.empty() || streams.size() != slots.size()){
        failure_reason = "Each stream needs a slot.";
        return false;
    }
    if (!(period_seconds > 0)){
        failure_reason = "No tick period was fitted.";
        return false;
    }
    if (!check_slots(slots, humanoids, failure_reason)){
        return false;
    }

    //  Every stream is placed on one grid, anchored at whichever blinked first.
    double earliest = streams[0].empty() ? 0 : streams[0][0].seconds;
    for (const std::vector<BlinkEvent>& stream : streams){
        if (stream.empty()){
            failure_reason = "One of the watchers saw no blinks at all.";
            return false;
        }
        earliest = std::min(earliest, stream[0].seconds);
    }

    struct Placed{
        uint64_t tick;
        BlinkType type;
    };
    std::vector<std::vector<Placed>> placed(streams.size());
    uint64_t last_tick = 0;

    for (size_t s = 0; s < streams.size(); s++){
        double phase = 0;
        std::vector<uint64_t> ticks = assign_tick_indices(streams[s], period_seconds, earliest, phase);
        for (size_t c = 0; c < ticks.size(); c++){
            uint64_t tick = ticks[c];
            //  A humanoid rolls once per tick, so two blinks on one tick means a misread.
            if (c != 0 && tick <= placed[s].back().tick){
                failure_reason = "Two blinks from one watcher landed on the same tick.";
                return false;
            }
            placed[s].emplace_back(Placed{tick, streams[s][c].type});
            last_tick = std::max(last_tick, tick);
        }
    }

    for (uint64_t tick = 0; tick <= last_tick; tick++){
        for (size_t s = 0; s < streams.size(); s++){
            BlinkSample sample;
            sample.advance = tick * humanoids + slots[s];
            for (const Placed& item : placed[s]){
                if (item.tick == tick){
                    sample.blinked = true;
                    sample.type = item.type;
                    break;
                }
                if (item.tick > tick){
                    break;
                }
            }
            samples.emplace_back(sample);
        }
    }

    std::sort(
        samples.begin(), samples.end(),
        [](const BlinkSample& a, const BlinkSample& b){ return a.advance < b.advance; }
    );

    uint64_t base = lowest_slot(slots);
    for (BlinkSample& sample : samples){
        sample.advance -= base;
    }
    return true;
}


bool last_blink_anchor(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    uint8_t humanoids,
    double period_seconds,
    uint64_t& advance,
    double& seconds,
    size_t& stream_index
){
    stream_index = 0;
    if (streams.empty() || streams.size() != slots.size() || !(period_seconds > 0)){
        return false;
    }
    std::string ignored;
    if (!check_slots(slots, humanoids, ignored)){
        return false;
    }

    //  The same shared origin build_samples() uses.
    //  Placing events against a different one would shift every tick index.
    double earliest = streams[0].empty() ? 0 : streams[0][0].seconds;
    for (const std::vector<BlinkEvent>& stream : streams){
        if (stream.empty()){
            return false;
        }
        earliest = std::min(earliest, stream[0].seconds);
    }

    bool found = false;
    for (size_t s = 0; s < streams.size(); s++){
        double phase = 0;
        std::vector<uint64_t> ticks = assign_tick_indices(streams[s], period_seconds, earliest, phase);
        if (ticks.empty()){
            continue;
        }
        double when = streams[s].back().seconds;
        if (found && when <= seconds){
            continue;
        }

        seconds = when;
        //  Numbered exactly as build_samples() numbers it.
        advance = ticks.back() * humanoids + slots[s] - lowest_slot(slots);
        stream_index = s;
        found = true;
    }
    return found;
}


bool step_blink_anchor(
    double elapsed_seconds,
    double period_seconds,
    uint8_t humanoids,
    uint64_t previous_advance,
    uint64_t& advance
){
    advance = previous_advance;
    if (!(period_seconds > 0) || humanoids == 0 || !(elapsed_seconds > 0)){
        return false;
    }
    long long ticks = std::llround(elapsed_seconds / period_seconds);
    if (ticks <= 0){
        return false;
    }
    advance = previous_advance + (uint64_t)ticks * humanoids;
    return true;
}




}
}
}
