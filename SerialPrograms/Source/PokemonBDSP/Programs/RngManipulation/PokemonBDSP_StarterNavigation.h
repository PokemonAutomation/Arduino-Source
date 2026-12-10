/*  BDSP Starter Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StarterNavigation_H
#define PokemonAutomation_PokemonBDSP_StarterNavigation_H

#include <stdint.h>
#include <cmath>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/Language.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_StatsCalculation.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspStarter{
    Turtwig,
    Chimchar,
    Piplup,
};


uint8_t starter_cursor_steps(BdspStarter starter);
const char* starter_slug(BdspStarter starter);
const Pokemon::BaseStats& starter_base_stats(BdspStarter starter);


//  The eyes watched in the bedroom: the player's only.
std::vector<BdspEyeTemplate> bedroom_eyes();

//  The eyes watched at the lake: the player's and Barry's.
std::vector<BdspEyeTemplate> lake_eyes();


//  Measured over 14 attempts spanning 40k to 734k advances, +/-0.01%
const double BDSP_SKIP_ADVANCES_PER_MINUTE = 19653;

//  Measured over the same attempts, +/-29
const double BDSP_SKIP_NAVIGATION_ADVANCES = 6902;

//  How far short of the target to stop quickly skipping advances. It must cover the
//  lakefront run (~536), the walk to the pre-briefcase spot (~66) and the shortest
//  press-to-starter span (168), plus about 2 sigma of skip scatter.
inline uint64_t bdsp_skip_buffer(double advances_skipped){
    return (uint64_t)(900 + 0.0002 * advances_skipped);
}


inline double bdsp_skip_landing_sigma(double advances_skipped){
    double from_rate = 0.0001 * advances_skipped;
    return std::sqrt(from_rate * from_rate + 67 * 67);
}


inline uint64_t bdsp_lake_advances_needed(double advances_skipped){
    return bdsp_skip_buffer(advances_skipped)
        + (uint64_t)(2 * bdsp_skip_landing_sigma(advances_skipped));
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


//  Mash A until the battle with the wild Starly is over.
bool clear_starter_battle(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

double seconds_to_move_to_starter(BdspStarter starter);


double seconds_from_select_to_confirm();


double seconds_from_briefcase_to_starly_ready();


double seconds_to_pre_briefcase();


//  After the starter battle: mash through dialogue until the menu opens.
bool open_menu(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

//  From the menu, open the starter's summary on its Trainer Memo page.
bool open_starter_summary(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

bool navigate_to_summary(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

bool read_observed_pokemon(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    Language language,
    const Pokemon::BaseStats& base_stats,
    uint8_t level,
    bool shiny,
    bool shiny_known,
    BdspObservedPokemon& observed
);


}
}
}
#endif
