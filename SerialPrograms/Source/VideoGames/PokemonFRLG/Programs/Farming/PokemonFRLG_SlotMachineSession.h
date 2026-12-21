/*  Slot Machine Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The Slot Machine Farmer's control loop, independent of the program framework: it talks to the console only
 *  through SlotIO (video frames, button presses, waits, logging), so it can also be driven by a simulator.
 */

#ifndef PokemonAutomation_PokemonFRLG_SlotMachineSession_H
#define PokemonAutomation_PokemonFRLG_SlotMachineSession_H

#include <stdint.h>
#include <stdexcept>
#include <string>

namespace PokemonAutomation{
    class ImageViewRGB32;
namespace NintendoSwitch{
namespace PokemonFRLG{

class SlotReelReader;


struct SlotConfig{
    uint64_t num_spins = 0;         //  0 = unlimited
    int64_t start_coins = 0;        //  0 = unknown (disables the coin target)
    int64_t stop_at_coins = 9990;
    bool fast_payout = true;
    bool save_debug_frames = false;
};

struct SlotStats{
    uint64_t spins = 0;
    uint64_t jackpots = 0;
    uint64_t wins = 0;
    uint64_t coins_won = 0;
    uint64_t coins_bet = 0;
    uint64_t off_target = 0;
    uint64_t missed = 0;
    uint64_t errors = 0;
};

enum class SlotButton{
    A,
    A_PLUS,     //  A + START (PLUS): skips the rest of a payout count
    DOWN,
};

enum class SlotLogLevel{
    INFO,
    RESULT,
    WIN,
    WARNING,
    CALIBRATION,
    ERROR,
};

//  Fatal problem: the program reports it with a screenshot and stops.
class SlotError : public std::runtime_error{
public:
    using std::runtime_error::runtime_error;
};


class SlotIO{
public:
    virtual ~SlotIO() = default;

    //  Seconds on a steady clock (any origin, shared by now() and frame timestamps).
    virtual double now() = 0;

    //  Blocks until a frame newer than the previous one is available; returns its timestamp. The frame's game
    //  screen is then available from game() until the next call.
    virtual double next_frame() = 0;
    virtual const ImageViewRGB32& game() const = 0;
    virtual void save_frame(const std::string& name) = 0;

    //  Press now (blocks until the press has been sent, i.e. for about `hold_ms`).
    virtual void press(SlotButton button, int hold_ms) = 0;
    //  Press as close as possible to time `t` (seconds, same clock as now()). Returns when sent.
    virtual void press_at(SlotButton button, double t, int hold_ms) = 0;
    virtual void wait(double seconds) = 0;

    virtual void log(const std::string& message, SlotLogLevel level) = 0;
    virtual void stats_changed(const SlotStats& stats) = 0;
    virtual void offset_changed(int offset_ms) = 0;

    //  Called once per spin before betting; returns the (possibly changed) settings. Return false to stop.
    virtual bool begin_spin(SlotConfig& config) = 0;
};


struct SlotSessionResult{
    SlotStats stats;
    double offset_ms = 0;
    int64_t coins_estimate = 0;
};

//  Plays until the configured spin count / coin target, or begin_spin() returns false.
//  offset_ms: initial press offset. calibrate: run the offset calibrator.
//  Throws SlotError on unrecoverable problems.
SlotSessionResult run_slot_session(
    SlotIO& io, const SlotReelReader& reader,
    SlotConfig config, double offset_ms, bool calibrate
);


}
}
}
#endif
