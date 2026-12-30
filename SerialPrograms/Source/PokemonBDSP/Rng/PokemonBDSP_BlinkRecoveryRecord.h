/*  BDSP Blink Recovery Record
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BlinkRecoveryRecord_H
#define PokemonAutomation_PokemonBDSP_BlinkRecoveryRecord_H

#include <stdint.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "Common/Cpp/Time.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  What the recovery loop last read.
struct RecoveryTrace{
    std::vector<std::vector<BlinkEvent>> streams;
    std::vector<double> thresholds;
    double period_seconds = 0;
    WallClock origin = WallClock::min();
};

//  Returns the record folder, or "" when the settings ask for no record.
//  Saves a screenshot of the scene and, if asked, turns on the watchers' crop saving.
std::string start_recovery_record(
    SingleSwitchProgramEnvironment& env,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers
);

//  Writes each watcher's match scores, the blinks read, and a summary.
//  "extra" adds lines to the summary, as name and value.
//  Does nothing if "folder" is empty.
void write_recovery_record(
    SingleSwitchProgramEnvironment& env,
    const std::string& folder,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    uint8_t humanoids,
    const RecoveryTrace& trace,
    const std::string& outcome,
    const std::string& reason,
    const std::string& state_kind,
    const Pokemon::Xorshift128State& state,
    const std::vector<uint8_t>& slots,
    const std::vector<std::pair<std::string, std::string>>& extra = {}
);

//  Where a state's predicted blinks and the blinks read disagree, for the log.
std::string describe_disagreements(
    const Pokemon::Xorshift128State& state,
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    uint8_t humanoids,
    double period_seconds,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers
);


}
}
}
#endif
