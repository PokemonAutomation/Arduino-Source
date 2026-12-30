/*  BDSP Secret Base Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Nothing but the player advances the RNG in the player's secret base,
 *  so it is a good place to find the state.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_SecretBaseNavigation_H
#define PokemonAutomation_PokemonBDSP_SecretBaseNavigation_H

#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkRecovery.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  One of the player's eyes, with the camera in front of the player in the secret base.
const ImageFloatBox SECRET_BASE_DEFAULT_EYE_BOX{0.454451, 0.629834, 0.040373, 0.077348};

//  In the Grand Underground, with the entrance to the player's secret base directly above:
//  go in, and move the camera in front of the player.
bool enter_secret_base(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);

//  Waits for the player to hold still in front of the camera.
BlinkSceneConfig secret_base_blink_scene();

//  With the camera in front of the player, leave the secret base,
//  then leave the Grand Underground to the overworld.
bool leave_secret_base_to_overworld(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
);


}
}
}
#endif
