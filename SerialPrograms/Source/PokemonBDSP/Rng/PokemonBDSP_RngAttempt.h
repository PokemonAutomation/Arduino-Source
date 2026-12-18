/*  BDSP RNG Attempt
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The parts of an attempt that the RNG programs share, and the loop that resets the game
 *  between attempts.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngAttempt_H
#define PokemonAutomation_PokemonBDSP_RngAttempt_H

#include <stdint.h>
#include <atomic>
#include <functional>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/Language.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP_RngTools.h"
#include "PokemonBDSP_TargetChase.h"

namespace PokemonAutomation{
    class CancellableScope;
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspAttemptOutcome{
    Abandoned,
    Missed,
    Hit,
    Unverifiable,
};


struct ResetLoopConfig{
    //  Stop after this many attempts. 0 for no limit.
    uint64_t max_resets = 0;
    //  Reset before the first attempt too, instead of starting from where the user left the game.
    bool reset_first = false;
    //  If set, runs in the Home menu before each reset.
    std::function<void()> before_reset;
    //  If set, it is told about each reset, and stops watching after each attempt.
    TargetChase* chase = nullptr;
};

//  Run "attempt" until it returns Hit, resetting the game in between.
//  An attempt that throws OperationFailedException is counted in "errors", and the next one starts.
//  Every attempt is counted in "resets".
//  Returns false if the limit was reached without a hit.
bool run_reset_loop(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ResetLoopConfig& config,
    std::atomic<uint64_t>& resets, std::atomic<uint64_t>& errors,
    const std::function<BdspAttemptOutcome()>& attempt
);

//  Log why an attempt is given up, and show it under Target. Returns Abandoned.
BdspAttemptOutcome abandon_attempt(
    Logger& logger, RngTargetDisplay& display, const std::string& reason
);


//  The advances of the hits from a searcher's scan().
template <typename Hit>
std::vector<uint64_t> hit_advances(const std::vector<Hit>& hits){
    std::vector<uint64_t> advances;
    for (const Hit& hit : hits){
        advances.emplace_back(hit.advances);
    }
    return advances;
}

//  Search for advances that make "pokemon" pass "filters".
//  "filters" and "scope" must outlive the search.
TargetSearch static_target_search(
    const Pokemon::BdspStaticTemplate& pokemon,
    const BdspRngFilterSnapshot& filters,
    CancellableScope& scope,
    uint8_t synchronize_nature = Pokemon::BDSP_NO_SYNCHRONIZE
);

//  Pick a target and wait until it is time to leave the blinks for the press.
//  If the state moves while waiting, aim again.
//  "describe_target", if set, returns a line to log for each target.
//  "action" is what the press does, such as "Using the Honey".
//  The other parameters are the same as for TargetChase::reach_target().
//  Returns false if no target could be reached, with the reason in chase.failure().
bool reach_and_hold(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    TargetChase& chase, const TargetChaseConfig& config, uint64_t span,
    const TargetSearch& search,
    const std::function<void(uint64_t target_advance)>& show_target,
    const std::function<std::string()>& describe_target,
    const std::string& action,
    const std::function<double()>& seconds_left = nullptr
);

//  Wait until the press is due, then press A, or run "press" if it is set.
//  "press" returns when the press was released.
//  "done" is logged after it, such as "Honey used".
//  Returns false if the moment had already passed.
bool press_on_time(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const TargetChase& chase, const std::string& done,
    const std::function<WallClock()>& press = nullptr
);


//  In a wild battle, catch the Pokemon and read its summary.
//  It must not be shiny.
//  "shiny_known" is whether the shiny check could tell that.
//  Leaves base_stats and level for the caller.
//  Returns false if it was not caught or its summary could not be reached.
bool catch_and_read(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug, bool shiny_known,
    BdspObservedPokemon& observed
);

//  Log where an attempt landed, and use it to update the correction,
//  unless the clock could not be confirmed before the press.
void record_landing(
    Logger& logger, AdvancesCorrection& correction, RngTargetDisplay& display,
    uint64_t target_advance, const BdspHitIdentification& hit,
    uint8_t humanoids, bool clock_trusted, bool auto_correct
);

//  Whether an attempt aimed at "target" on "target_advance" hit,
//  from "hit", the advance that made what was read.
//  If that could not be told, it is a hit when what was read fits the target.
//  A miss still stops the program
//  if "landed_wanted" says the Pokemon made on the advance it landed on passes the filters.
//  Logs which, counts it in "hits" or "missed",
//  and sends "notification" when the program stops, with the seeds and advance from "state".
BdspAttemptOutcome judge_landing(
    SingleSwitchProgramEnvironment& env,
    EventNotificationOption& notification, const std::string& title,
    const RngStateDisplay& state,
    std::atomic<uint64_t>& hits, std::atomic<uint64_t>& missed,
    const BdspHitIdentification& hit, const BdspObservedPokemon& observed,
    uint64_t target_advance, const Pokemon::BdspPokemonResult& target,
    const std::function<bool(uint64_t advance, Pokemon::BdspPokemonResult& landed)>& landed_wanted
);


}
}
}
#endif
