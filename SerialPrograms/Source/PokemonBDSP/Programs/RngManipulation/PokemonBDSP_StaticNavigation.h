/*  BDSP Static Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StaticNavigation_H
#define PokemonAutomation_PokemonBDSP_StaticNavigation_H

#include <string>
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP_StaticEncounters.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  From the entrance, walk in and up to the Pokemon.
bool walk_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const StaticEncounter& encounter, std::string& failure
);




}
}
}
#endif
