/*  BDSP Roamer Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RoamerNavigation_H
#define PokemonAutomation_PokemonBDSP_RoamerNavigation_H

#include <string>
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The steps from setting Mesprit or Cresselia loose to meeting it on Route 202.
//  Unless noted, each returns false with a reason in "failure" if it did not work.

//  After the A press that sets Mesprit loose, clear the dialogue that follows and leave the cave.
bool leave_mesprit_cave(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

//  After the A press that sets Cresselia loose, clear the dialogue, collect the feather it left,
//  leave the clearing, and have the sailor take the player back to Canalave City.
bool leave_cresselia_clearing(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

//  In the overworld, show the small view of the Poketch if it isn't already.
bool show_small_poketch(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

//  Where the player flies to Sandgem Town from, which is where the map's cursor starts.
enum class FlyFrom{
    LakeVerity,
    CanalaveCity,
    Route202,
};
//  Fly to Sandgem Town with the Town Map.
bool fly_to_sandgem_town(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    FlyFrom from, std::string& failure
);

//  From where flying to Sandgem Town lands, walk up onto Route 202.
//  This ends three steps past the border.
bool walk_to_route_202(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

//  Step in and out of Sandgem Town until the Marking Map shows the roaming Pokemon on Route 202.
//  This ends on Route 202, one step from Sandgem Town.
bool wait_for_roamer_on_route_202(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

//  From the border with Sandgem Town, use a Repel and walk to the grass on Route 202.
bool enter_grass_with_repel(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

enum class GrassResult{
    Encounter,
    RepelEnded,     //  its messages are closed
    Failed,         //  with a reason in "failure"
};
//  Spin in the grass until an encounter starts or the Repel ends.
GrassResult spin_in_grass(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);


}
}
}
#endif
