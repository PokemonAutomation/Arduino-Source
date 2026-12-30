/*  BDSP RNG Targets
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngTargets_H
#define PokemonAutomation_PokemonBDSP_RngTargets_H

#include <stddef.h>
#include <stdint.h>
#include <string>
#include "Pokemon/Pokemon_BdspRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


struct BdspRngTargetInfo{
    const char* slug;
    Pokemon::BdspStaticTemplate pokemon;
};


//  The target for a slug. "starter" is for all three starters.
const BdspRngTargetInfo& bdsp_rng_target_info(const std::string& slug);


}
}
}
#endif
