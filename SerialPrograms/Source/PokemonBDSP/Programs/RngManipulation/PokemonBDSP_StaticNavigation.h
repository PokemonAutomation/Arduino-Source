/*  BDSP Static Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StaticNavigation_H
#define PokemonAutomation_PokemonBDSP_StaticNavigation_H

#include <string>
#include "Common/Cpp/Time.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP_StaticEncounters.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  From the entrance, walk in and up to the Pokemon.
//  If the encounter needs the Azure Flute, play it instead of walking in.
bool walk_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const StaticEncounter& encounter, std::string& failure
);

//  With the menu's last B press to come, close the menu and step up to the Pokemon.
//  Once its dialogue box is up, press A once, ready for the press that starts the battle.
//  Fails if either dialogue box is not seen by "deadline".
bool step_up_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock deadline, std::string& failure
);

//  With the menu's last B press to come, close the menu and run up to the Pokemon.
//  Returns once its dialogue box is up, without pressing anything more.
bool run_up_to_static_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);


}
}
}
#endif
