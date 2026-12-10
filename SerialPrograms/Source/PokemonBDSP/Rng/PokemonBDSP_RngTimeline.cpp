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

enum class TimelineEventType : uint8_t{
    HumanoidTick = 0,
    PokemonBlink = 1,
};

struct TimelineEvent{
    double time_seconds;
    TimelineEventType type;
    uint8_t index;

    //  Member order is the tie-break
    auto operator<=>(const TimelineEvent&) const = default;
};

using TimelineQueue = std::priority_queue<
    TimelineEvent, std::vector<TimelineEvent>, std::greater<TimelineEvent>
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
    const BdspTimelineContext& context,
    uint64_t max_advances
){
    BdspTimelineResult result;
    double now = 0.0;

    spend_advances(result, rng, now, 1);
    if (context.plus_one_on_menu_close){
        spend_advances(result, rng, now, 1);
    }

    now += context.white_delay_seconds;

    spend_advances(result, rng, now, context.advance_delay);

    TimelineQueue queue;
    for (uint8_t c = 0; c < context.humanoids; c++){
        queue.push(TimelineEvent{now + BDSP_HUMANOID_TICK_SECONDS, TimelineEventType::HumanoidTick, c});
    }
    for (uint8_t c = 0; c < context.pokemon_models; c++){
        double interval = bdsp_pokemon_blink_interval(rng.next());
        result.advance_times.emplace_back(now);
        queue.push(TimelineEvent{now + interval, TimelineEventType::PokemonBlink, c});
    }

    uint64_t events_handled = 0;
    bool second_delay_spent = false;

    while (result.advance_times.size() < max_advances){
        if (queue.empty()){
            result.end_state = rng.state();
            return result;
        }

        TimelineEvent event = queue.top();
        queue.pop();
        now = event.time_seconds;

        if (context.advance_delay_2 != 0
            && !second_delay_spent
            && events_handled >= context.advance_delay_2_after_events
        ){
            spend_advances(result, rng, now, context.advance_delay_2);
            second_delay_spent = true;
        }

        switch (event.type){
        case TimelineEventType::HumanoidTick:
            rng.next();
            result.advance_times.emplace_back(now);
            event.time_seconds += BDSP_HUMANOID_TICK_SECONDS;
            break;

        case TimelineEventType::PokemonBlink:
            event.time_seconds += bdsp_pokemon_blink_interval(rng.next());
            result.advance_times.emplace_back(now);
            break;
        }

        queue.push(event);
        events_handled++;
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
