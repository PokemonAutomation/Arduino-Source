/*  BDSP RNG State Reidentifier
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StateReidentifier_H
#define PokemonAutomation_PokemonBDSP_StateReidentifier_H

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP_BlinkModel.h"

namespace PokemonAutomation{
    class Cancellable;
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class ReidentifyMethod{
    Intervals,
    Types,
};


struct ReidentifyRequest{
    Pokemon::Xorshift128State base_state;
    uint64_t search_min = 0;
    uint64_t search_max = 1000000;
    uint8_t humanoids = 1;
    ReidentifyMethod method = ReidentifyMethod::Intervals;
    std::vector<uint32_t> intervals;
    std::vector<BlinkType> types;
};

struct ReidentifyResult{
    bool success = false;
    bool ambiguous = false;
    size_t match_count = 0;
    uint64_t advances_to_first_blink = 0;
    uint64_t advances_to_last_blink = 0;
    std::string failure_reason;
};


//  A placement checked against every blink a stream holds, not only the matched chain.
struct PlacementCheck{
    bool consistent = false;
    size_t rolls_checked = 0;
    size_t missing = 0;     //  the RNG blinked here and the watcher saw nothing
    size_t spurious = 0;    //  the watcher saw a blink where the RNG has none
};

//  A missed blink merges two gaps into one, and the merged chain can fit the RNG somewhere else.
//  Checking every tick the stream covers, in both directions, catches that.
//  "ticks" are the tick offsets of the observed blinks (ticks[0] == 0),
//  and "first_advance" is the advance of the first one.
PlacementCheck check_placement_against_stream(
    const Pokemon::Xorshift128State& base_state,
    uint64_t first_advance,
    uint8_t humanoids,
    const std::vector<uint64_t>& ticks
);

ReidentifyResult reidentify_advances(
    const ReidentifyRequest& request,
    Logger* logger = nullptr,
    Cancellable* cancellable = nullptr
);


}
}
}
#endif
