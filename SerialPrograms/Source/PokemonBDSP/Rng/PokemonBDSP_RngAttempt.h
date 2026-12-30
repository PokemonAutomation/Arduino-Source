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
#include <optional>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/Language.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngOptions.h"
#include "PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP_RngTools.h"
#include "PokemonBDSP_TargetAdvancer.h"

namespace PokemonAutomation{
    class CancellableScope;
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The stats every RNG program shows.
struct BdspRngStats : public StatsTracker{
    BdspRngStats();

    std::atomic<uint64_t>& resets;
    std::atomic<uint64_t>& missed;
    std::atomic<uint64_t>& hits;
    std::atomic<uint64_t>& shinies;
    std::atomic<uint64_t>& errors;
};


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
    TargetAdvancer* advancer = nullptr;
    //  If set, runs after each attempt that started, outside the error handling,
    //  so anything it throws stops the program.
    //  It returns true to stop, in place of stopping on a hit.
    //  Setting "reset" to false starts the next attempt where this one left off.
    std::function<bool(BdspAttemptOutcome outcome, bool& reset)> after_attempt;
};

//  Run "attempt" until it returns Hit, or until "after_attempt" says to stop,
//  resetting the game in between.
//  An attempt that throws OperationFailedException is counted in "errors", and the next one starts.
//  Every attempt is counted in "resets" as it starts, so its notifications include it.
//  Returns false if the limit was reached first.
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


//  The Switch's clock, set to a fixed hour before each reset,
//  so the time of day stays the same from one attempt to the next.
class ResetClock{
public:
    //  From the Home menu, set the clock to "hour":00.
    void set(SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t hour);

    //  Seconds until "hours" have passed since the clock was last set, less "margin_seconds".
    //  Never below 0.
    double seconds_left(double hours, double margin_seconds) const;

private:
    WallClock m_set_at;
};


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
//  "describe_target" is given each target's advance and returns what is made there,
//  which is shown under Target, and logged as "label" once it is in reach.
//  If it returns nothing, it must update "target_display" itself.
//  "action" is what the press does, such as "Using the Honey".
//  The other parameters are the same as for TargetAdvancer::reach_target().
//  Returns false if no target could be reached, with the reason in advancer.failure().
bool reach_and_hold(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    TargetAdvancer& advancer, const TargetAdvancerConfig& config, uint64_t span,
    const TargetSearch& search,
    RngTargetDisplay& target_display, const RngStateDisplay& state_display,
    const std::string& label,
    const std::function<std::optional<BdspPokemonDetails>(uint64_t target_advance)>& describe_target,
    const std::string& action,
    const std::function<double()>& seconds_left = nullptr
);

//  Wait until "when". Returns false, without waiting, if it has already passed.
bool wait_until_moment(ProControllerContext& context, Logger& logger, WallClock when);

//  Wait until "press_time", then press A, or run "press" if it is set.
//  "press" returns when the press was released.
//  Returns the seconds from "press_time" to the release, or -1 if the moment had already passed.
double press_at(
    ProControllerContext& context, Logger& logger, WallClock press_time,
    const std::function<WallClock()>& press = nullptr
);

//  The same for the press "advancer" aimed.
//  "done" is logged after it, such as "Honey used".
//  Returns false if the moment had already passed.
bool press_on_time(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const TargetAdvancer& advancer, const std::string& done,
    const std::function<WallClock()>& press = nullptr
);


//  If "shiny" is set, count a shiny, and a hit if "target" was shiny too,
//  and log that the program stops.
//  Call this before sending a notification, so the notification shows the new count.
//  Returns "shiny".
bool record_shiny(
    SingleSwitchProgramEnvironment& env, bool shiny, const Pokemon::BdspPokemonResult& target,
    BdspRngStats& stats
);

struct BattleShinyCheck{
    bool shiny = false;
    bool known = false;     //  whether the check could tell either way
};

//  At the start of a battle, check whether the wild Pokemon ("wild" true)
//  or the player's own is shiny.
//  A shiny is counted as in record_shiny(),
//  sends "shiny_notification" with "title", "fields" and "target",
//  and records a video if "take_video" is set.
BattleShinyCheck check_battle_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool wild, std::chrono::seconds timeout, bool use_sound,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& target,
    bool take_video,
    BdspRngStats& stats
);

//  At the start of a wild battle, check whether the Pokemon is shiny.
//  A shiny is recorded, sends "shiny_notification" with "title", and is left for the user to catch.
//  Otherwise, catch the Pokemon and read its summary into "observed",
//  leaving base_stats and level for the caller.
//  Returns the outcome if the attempt ends here: Hit for a shiny,
//  or Unverifiable, counted as an error, if the summary could not be read.
std::optional<BdspAttemptOutcome> check_wild_battle(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title, const RngStateDisplay& state,
    uint64_t target_advance, const BdspPokemonDetails& target,
    bool take_video,
    BdspRngStats& stats,
    BdspObservedPokemon& observed
);

//  Log the actual advance against the target, and use it to update the correction,
//  unless the clock could not be confirmed before the press.
//  A changed correction is kept within the limits of "option", and shown and saved there.
void update_correction(
    Logger& logger, AdvancesCorrection& correction, RngAdvancesCorrectionOption& option,
    uint64_t target_advance, const BdspActualAdvance& actual,
    uint8_t humanoids, bool clock_trusted, bool auto_correct
);

//  Whether an attempt aimed at "target" on "target_advance" hit,
//  from "actual", the advance that made what was read.
//  If that could not be told, it is a hit when what was read fits the target.
//  A miss still stops the program
//  if "actual_wanted" says the Pokemon made on the actual advance passes the filters.
//  Logs which, counts the hit or miss,
//  and sends "notification" when the program stops, with the seeds and advance from "state".
BdspAttemptOutcome judge_attempt(
    SingleSwitchProgramEnvironment& env,
    EventNotificationOption& notification, const std::string& title,
    const RngStateDisplay& state,
    BdspRngStats& stats,
    const BdspActualAdvance& actual, const BdspObservedPokemon& observed,
    uint64_t target_advance, const BdspPokemonDetails& target,
    const std::function<bool(uint64_t advance, BdspPokemonDetails& made)>& actual_wanted
);


//  What an attempt at a Pokemon from a BdspStaticTemplate aimed at.
struct StaticAttempt{
    //  The state "target_advance" is counted from.
    Pokemon::Xorshift128State base_state;
    Pokemon::BdspStaticTemplate pokemon;
    uint8_t synchronize_nature = Pokemon::BDSP_NO_SYNCHRONIZE;

    uint64_t target_advance = 0;
    BdspPokemonDetails target;
    //  How far from the target to look for the actual advance.
    uint64_t radius = 20;

    //  For update_correction().
    uint8_t humanoids = 1;
    bool clock_trusted = true;
};

//  Find the actual advance of "attempt" from "observed", update the correction,
//  then judge the attempt as above.
//  "observed" needs no base stats or level.
BdspAttemptOutcome judge_static_attempt(
    SingleSwitchProgramEnvironment& env,
    EventNotificationOption& notification, const std::string& title,
    const RngStateDisplay& state,
    BdspRngStats& stats,
    AdvancesCorrection& correction, RngAdvancesCorrectionOption& correction_option, bool auto_correct,
    const BdspRngFilterSnapshot& filters,
    const StaticAttempt& attempt, BdspObservedPokemon observed
);


}
}
}
#endif
