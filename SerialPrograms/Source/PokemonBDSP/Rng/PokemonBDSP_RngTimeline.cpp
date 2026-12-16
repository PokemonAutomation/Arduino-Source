/*  BDSP RNG Timeline
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <compare>
#include <functional>
#include <queue>
#include <vector>
#include "PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP_RngTimeline.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


namespace{

//  A Starly's next blink.
struct StarlyBlink{
    double time_seconds;
    uint8_t index;

    //  Member order is the tie-break
    auto operator<=>(const StarlyBlink&) const = default;
};

using BlinkQueue = std::priority_queue<
    StarlyBlink, std::vector<StarlyBlink>, std::greater<StarlyBlink>
>;

}


static void spend_advances(
    BdspTimelineResult& result, Xorshift128& rng,
    double now_seconds, uint64_t count
){
    for (uint64_t c = 0; c < count; c++){
        rng.next();
        result.advance_times.emplace_back(now_seconds);
    }
}


BdspTimelineResult simulate_timeline(
    Xorshift128 rng,
    const StarterTimeline& timeline,
    uint64_t max_advances
){
    BdspTimelineResult result;
    double now = 0.0;

    //  Opening the briefcase, then the first burst.
    spend_advances(result, rng, now, 1 + (uint64_t)timeline.first_burst);

    BlinkQueue queue;
    for (uint8_t c = 0; c < timeline.starly; c++){
        double interval = bdsp_pokemon_blink_interval(rng.next());
        result.advance_times.emplace_back(now);
        queue.push(StarlyBlink{now + interval, c});
    }

    uint64_t blinks = 0;
    bool second_burst_spent = false;

    while (result.advance_times.size() < max_advances){
        if (queue.empty()){
            result.end_state = rng.state();
            return result;
        }

        StarlyBlink blink = queue.top();
        queue.pop();
        now = blink.time_seconds;

        if (!second_burst_spent && blinks >= timeline.second_burst_after_blinks){
            spend_advances(result, rng, now, timeline.second_burst);
            second_burst_spent = true;
        }

        blink.time_seconds += bdsp_pokemon_blink_interval(rng.next());
        result.advance_times.emplace_back(now);

        queue.push(blink);
        blinks++;
    }

    result.end_state = rng.state();
    result.reached_target = true;
    return result;
}


bool time_of_advance(const BdspTimelineResult& result, uint64_t advance, double& seconds){
    if (advance >= result.advance_times.size()){
        return false;
    }
    seconds = result.advance_times[(size_t)advance];
    return true;
}




}
}
}
