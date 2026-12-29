/*  RNG Database
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonFRLG_RngStatsDatabase_H
#define PokemonAutomation_PokemonFRLG_RngStatsDatabase_H

#include "Pokemon/Pokemon_AdvRng.h"
#include "Pokemon/Pokemon_RngStatsDatabase.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace Pokemon;

//  The FRLG species data.
const RngStatsDatabase& frlg_rng_stats();

//  Returns the name of the ability in the given slot
std::string ability_name(const RngStats* stats, AdvAbility ability);

//  Returns the gender implied by a PID's gender value
std::string gender_name(const RngStats* stats, uint8_t gender_value);



}
}
}
#endif
