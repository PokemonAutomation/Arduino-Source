/*  BDSP Blink Extraction
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BlinkExtraction_H
#define PokemonAutomation_PokemonBDSP_BlinkExtraction_H

#include <stddef.h>
#include <string>
#include <vector>
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP/Rng/PokemonBDSP_StateSolver.h"
#include "PokemonBDSP_EyeBlinkDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


struct Blink{
    double seconds = 0;
    double depth = 0;
    size_t frames = 0;
};

struct BlinkEvent{
    double seconds = 0;
    BlinkType type = BlinkType::Single;
};

struct TickFit{
    double period_seconds = 0;
    double rms_ticks = 0;
    double worst_ticks = 0;
};


// Where the watcher sits when the eye is open: the median match.
double blink_resting_match(const std::vector<BlinkMatchSample>& samples);

struct BlinkThresholdStats{
    double typical_depth = -1;
    double noise = 0;
    double threshold = 0;
    double deepest = 0;
    size_t dips = 0;
};

// How far the match has to fall below its resting level to count as a blink.
double blink_threshold(
    const std::vector<BlinkMatchSample>& samples,
    BlinkThresholdStats* stats = nullptr
);


std::vector<Blink> extract_blinks(
    const std::vector<BlinkMatchSample>& samples, double threshold,
    WallClock origin = WallClock::min()
);

// Group blinks within "double_blink_seconds" into the same roll.
// Ones closer than "same_blink_seconds" are considered the same blink
std::vector<BlinkEvent> group_blinks(
    const std::vector<Blink>& blinks,
    double double_blink_seconds = 0.55,
    double same_blink_seconds = 0.15
);

// The NPC blink timer checks every 1.017 s but can vary a bit
TickFit fit_tick_period(
    const std::vector<BlinkEvent>& events,
    double lowest_seconds = 1.000,
    double highest_seconds = 1.040
);

// Assigns an advance and type (single/double) to each tick.
// Advances are numbered from the lowest occupied slot, so the first sample is always at advance zero.
bool build_samples(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    uint8_t humanoids,
    double period_seconds,
    std::vector<BlinkSample>& samples,
    std::string& failure_reason
);

bool last_blink_anchor(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    uint8_t humanoids,
    double period_seconds,
    uint64_t& advance,
    double& seconds,
    size_t& stream_index
);

void blink_stream_phases(
    const std::vector<std::vector<BlinkEvent>>& streams,
    double period_seconds,
    std::vector<double>& phases
);

// Gaps between consecutive blinks in one stream, from "first" to the end.
// One phase is fitted across the whole chain, so one gap near half a tick can't shift every later position.
// Fails if two blinks land on one tick.
bool blink_intervals(
    const std::vector<BlinkEvent>& stream,
    size_t first,
    double period_seconds,
    std::vector<uint32_t>& intervals
);


//  Move an anchor forward onto a later blink from the same stream.
bool step_blink_anchor(
    double elapsed_seconds,
    double period_seconds,
    uint8_t humanoids,
    uint64_t previous_advance,
    uint64_t& advance
);


}
}
}
#endif
