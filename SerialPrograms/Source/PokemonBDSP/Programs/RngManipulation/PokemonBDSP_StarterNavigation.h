/*  BDSP Starter Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StarterNavigation_H
#define PokemonAutomation_PokemonBDSP_StarterNavigation_H

#include <stddef.h>
#include <stdint.h>
#include <cmath>
#include <functional>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkModel.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspStarter{
    Turtwig,
    Chimchar,
    Piplup,
};


//  The eyes watched in the bedroom: the player's only.
std::vector<BdspEyeTemplate> bedroom_eyes();

//  The eyes watched at the lake: the player's and Barry's.
std::vector<BdspEyeTemplate> lake_eyes();


//  How many advances pass each minute at the skip spot.
const double BDSP_SKIP_ADVANCES_PER_MINUTE = 19653;

//  How many advances the walks to and from the skip spot add.
const double BDSP_SKIP_NAVIGATION_ADVANCES = 6902;

//  How far short of the target to stop quickly skipping advances.
//  It must cover the run to the lakefront, the walk to the pre-briefcase spot
//  and the shortest press-to-starter span, plus room for how much the skip varies.
inline uint64_t bdsp_skip_buffer(double advances_skipped){
    return (uint64_t)(900 + 0.0002 * advances_skipped);
}


inline double bdsp_skip_error_sigma(double advances_skipped){
    double from_rate = 0.0001 * advances_skipped;
    return std::sqrt(from_rate * from_rate + 67 * 67);
}


inline uint64_t bdsp_lake_advances_needed(double advances_skipped){
    return bdsp_skip_buffer(advances_skipped)
        + (uint64_t)(2 * bdsp_skip_error_sigma(advances_skipped));
}


void navigate_bedroom_to_skip_spot(Logger& logger, ProControllerContext& context);

void navigate_skip_spot_to_lakefront(Logger& logger, ProControllerContext& context);


void navigate_to_lake_blinks(Logger& logger, ProControllerContext& context);

void navigate_to_pre_briefcase(SingleSwitchProgramEnvironment& env, ProControllerContext& context);


bool issue_starter_sequence(
    ProControllerContext& context,
    BdspStarter starter,
    double starly_seconds,
    double select_seconds,
    double confirm_seconds,
    std::string& failure_reason
);


//  Mash through the battle with the wild Starly and the talk after it, back to the overworld.
bool clear_starter_battle(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

double seconds_to_move_to_starter(BdspStarter starter);


double seconds_from_select_to_confirm();


double seconds_from_briefcase_to_starly_ready();


double seconds_to_pre_briefcase();


//  What happens to the RNG after the briefcase is opened in the starter scene.
//  Nobody's eyes roll for blinks here, only the two Starly's.
//  Opening the briefcase takes one roll, then a burst of rolls comes,
//  then each Starly's first blink is drawn.
//  After some Starly blinks a second burst comes.
//  The starter is made a fixed number of advances after it is accepted.
struct StarterTimeline{
    uint8_t starly = 2;
    uint32_t first_burst = 41;
    uint32_t second_burst = 48;
    uint32_t second_burst_after_blinks = 10;
    uint32_t advances_after_accept = 65;
};


//  When to make the presses after the briefcase press, in seconds after it.
struct PressSchedule{
    uint64_t span = 0;
    double starly_seconds = 0;
    double select_seconds = 0;
    double confirm_seconds = 0;
};

//  How long the navigation between the presses takes.
struct NavigationTimings{
    double ready_seconds = 0;
    double move_seconds = 0;
    double prompt_seconds = 0;
    double guard_seconds = 0.30;
};


struct TargetSearchRequest{
    Pokemon::Xorshift128State state;
    StarterTimeline timeline;
    NavigationTimings timings;
    Pokemon::BdspStaticTemplate pokemon;
    uint8_t humanoids = 1;
    double tick_seconds = BDSP_HUMANOID_TICK_SECONDS;
    uint64_t first_press = 0;
    uint64_t window_advances = 0;
    size_t max_schedules = 8;
    std::function<bool(const Pokemon::BdspPokemonResult& result)> wanted;
};


struct TargetSelectionResult{
    bool success = false;
    uint64_t press_advance = 0;
    uint64_t target_advance = 0;
    PressSchedule schedule;
    Pokemon::BdspPokemonResult target;
    std::string failure_reason;
};


//  The soonest press in the window that leads to a wanted starter.
TargetSelectionResult select_target(const TargetSearchRequest& request);



}
}
}
#endif
