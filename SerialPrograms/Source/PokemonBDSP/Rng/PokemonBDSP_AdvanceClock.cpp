/*  BDSP Advance Clock
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <cmath>
#include "PokemonBDSP_AdvanceClock.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


uint64_t AdvanceClock::advance_at(WallClock time) const{
    double elapsed = std::chrono::duration_cast<std::chrono::duration<double>>(
        time - anchor_time
    ).count();
    double advances = elapsed / tick_seconds * (double)humanoids;
    double position = (double)anchor_advance + advances;
    return position <= 0 ? 0 : (uint64_t)position;
}

WallClock AdvanceClock::time_of_advance(uint64_t advance) const{
    if (humanoids == 0){
        return anchor_time;
    }

    int64_t ticks = (int64_t)(advance / humanoids) - (int64_t)(anchor_advance / humanoids);
    return anchor_time + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>((double)ticks * tick_seconds)
    );
}

WallClock AdvanceClock::middle_of_advance(uint64_t advance) const{
    return time_of_advance(advance) - std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(tick_seconds / 2)
    );
}

WallClock AdvanceClock::press_time(uint64_t advance) const{
    return middle_of_advance(advance) + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(press_delay_seconds)
    );
}

double AdvanceClock::seconds_since_tick(WallClock time) const{
    if (!(tick_seconds > 0)){
        return 0;
    }
    double elapsed = std::chrono::duration_cast<std::chrono::duration<double>>(
        time - anchor_time
    ).count();
    double ticks = elapsed / tick_seconds;
    return (ticks - std::floor(ticks)) * tick_seconds;
}


}
}
}
