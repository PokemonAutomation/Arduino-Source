/*  BDSP Blink Hold
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BlinkHold_H
#define PokemonAutomation_PokemonBDSP_BlinkHold_H

#include <stdint.h>
#include <memory>
#include <vector>
#include "CommonTools/InferenceCallbacks/InferenceCallback.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class HoldOutcome{
    Ready,              //  time to leave for the press
    ReadyUnconfirmed,   //  time to leave, but the newest blinks did not fit the clock
    StateMoved,         //  "recovery" is renumbered, so the press has to be chosen again
};

struct HoldResult{
    HoldOutcome outcome = HoldOutcome::Ready;
    uint64_t new_base = 0;
};

//  Hold position, re-anchoring periodically, until the press is close enough.
//  Returns early if the state is found to have moved
HoldResult hold_and_reanchor(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkRecovery& recovery,
    const BlinkRecoveryConfig& config,
    uint64_t press_advance,
    double lead_seconds,
    RngStateDisplay& display
);


}
}
}
#endif
