/*  BDSP Advance Clock
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_AdvanceClock_H
#define PokemonAutomation_PokemonBDSP_AdvanceClock_H

#include <stdint.h>
#include <chrono>
#include "Common/Cpp/Time.h"
#include "PokemonBDSP_BlinkModel.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


inline WallDuration to_duration(double seconds){
    return std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(seconds));
}
inline double seconds_between(WallClock from, WallClock to){
    return std::chrono::duration<double>(to - from).count();
}


struct AdvanceClock{
    WallClock anchor_time{};
    uint64_t anchor_advance = 0;
    double tick_seconds = BDSP_HUMANOID_TICK_SECONDS;
    uint8_t humanoids = 1;
    double press_delay_seconds = BDSP_PRESS_DELAY_SECONDS;

    uint64_t advance_at(WallClock time) const;


    //  the tick's leading edge, not necessarily safe to aim at
    WallClock time_of_advance(uint64_t advance) const;

    //  half a tick earlier
    WallClock middle_of_advance(uint64_t advance) const;

    //  When to press to act on "advance": "press_delay_seconds" after the middle of its tick.
    WallClock press_time(uint64_t advance) const;

    //  Seconds from the last tick, as the blinks show it, to "time". 0 up to the tick length.
    double seconds_since_tick(WallClock time) const;
};


}
}
}
#endif
