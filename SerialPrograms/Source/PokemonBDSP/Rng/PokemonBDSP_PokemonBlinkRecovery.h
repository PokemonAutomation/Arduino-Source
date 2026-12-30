/*  BDSP Pokemon Blink Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_PokemonBlinkRecovery_H
#define PokemonAutomation_PokemonBDSP_PokemonBlinkRecovery_H

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonTools/InferenceCallbacks/InferenceCallback.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_PokemonStateReidentifier.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The state where Pokemon blink too, placed against a known state.
//  Advances are counted from "base_state".
struct PokemonBlinkRecovery{
    bool success = false;
    Pokemon::Xorshift128State base_state;
    PokemonBlinkModel model;           //  with the tick length the blinks show
    WallClock tick_zero{};                  //  when tick 0 happened
    uint64_t ticks = 0;                     //  the guesses fit every tick before this one
    std::vector<PokemonBlinkGuess> guesses;
    std::vector<double> thresholds;
    std::vector<uint8_t> slots;
    uint64_t search_min = 0;
    uint64_t search_max = 0;
    std::string record_folder;
    std::string failure_reason;

    //  Times the eye was not watched, such as during the interaction. Anything fits the ticks then.
    std::vector<std::pair<WallClock, WallClock>> unwatched;
    //  Blinks after this, such as once the camera zooms in, are moved back onto the ticks by their average offset.
    WallClock shifted_after = WallClock::max();
    //  Where the interaction's rolls are in the model's extra rolls, and how they were first counted.
    //  If the blinks stop fitting the count they settle on, it is counted as at first again.
    size_t interaction_index = SIZE_MAX;
    PokemonBlinkExtraRolls interaction_counted;
    //  Which watcher is on the Pokemon's own eye, if it is watched after the interaction, and since when.
    //  The player's eye can't be seen then, so the ticks are counted on from its earlier blinks.
    size_t pokemon_watcher = SIZE_MAX;
    WallClock pokemon_watched_from = WallClock::max();
    size_t pokemon_blinks_seen = 0;
    //  When to next move the right joystick so the screen does not dim.
    //  Kept here, since following is often called for only a few seconds at a time.
    WallClock next_nudge = WallClock::min();

    WallClock tick_time(uint64_t tick) const;
    //  The first tick at or after "time".
    uint64_t tick_after(WallClock time) const;

    //  The lowest and highest next advance among the guesses.
    uint64_t lowest_next_advance() const;
    uint64_t highest_next_advance() const;
    //  Roughly how far the state has advanced at "time", from the average rate.
    double advance_estimate(WallClock time) const;
};

//  Seconds after the streams' origin where tick 0 falls,
//  fitted to every blink, with the earliest blink on tick 0.
double fit_tick_zero(const std::vector<std::vector<BlinkEvent>>& streams, double tick_seconds);

//  Each stream's blinks as ticks counted from "tick_zero", for reidentify_advances_with_pokemon().
//  "ticks" is set to one past the last blink's tick.
//  Returns false if two blinks of one stream fall on the same tick.
bool pokemon_blink_eyes(
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    WallClock origin,
    WallClock tick_zero,
    double tick_seconds,
    std::vector<PokemonBlinkEye>& eyes,
    uint64_t& ticks
);

//  Find how far a known state has advanced, where Pokemon blink as well as humanoids.
//  "model" gives the number of humanoids and Pokemon. The tick length is measured from the blinks.
//  The search range is for the first roll of the first tick a blink is seen on.
//  Single and double blinks are not told apart, since they are often misread.
PokemonBlinkRecovery reidentify_state_from_pokemon_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const PokemonBlinkModel& model,
    const Pokemon::Xorshift128State& base_state,
    uint64_t search_min,
    uint64_t search_max
);

//  Keep watching until "until", and narrow the guesses with each new blink.
//  Returns false if no guess fits the blinks any more, such as when the state moved.
bool follow_state_from_pokemon_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    const BlinkRecoveryConfig& config,
    PokemonBlinkRecovery& pokemon_state,
    WallClock until
);

//  Save the record with every blink seen so far.
//  Does nothing if records are turned off.
void save_pokemon_recovery_record(
    SingleSwitchProgramEnvironment& env,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const PokemonBlinkRecovery& pokemon_state,
    const std::string& outcome
);



}
}
}
#endif
