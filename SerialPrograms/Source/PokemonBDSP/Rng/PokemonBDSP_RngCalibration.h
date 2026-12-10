/*  BDSP RNG Calibration
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngCalibration_H
#define PokemonAutomation_PokemonBDSP_RngCalibration_H

#include <stdint.h>
#include <string>
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_NatureChecker.h"
#include "Pokemon/Pokemon_RngStatsDatabase.h"
#include "Pokemon/Pokemon_StatsCalculation.h"
#include "PokemonBDSP/PokemonBDSP_SummaryNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


Pokemon::NatureAdjustment bdsp_nature_adjustment(uint8_t nature, size_t stat_index);

Pokemon::StatReads bdsp_expected_stats(
    const Pokemon::BdspPokemonResult& generated,
    const Pokemon::BaseStats& base_stats,
    uint8_t level
);


struct BdspHitIdentification{
    bool success = false;
    uint64_t advance = 0;
    int64_t offset = 0;
    size_t candidates = 0;
    std::string failure_reason;
};


BdspHitIdentification identify_hit_advance(
    const Pokemon::Xorshift128State& state,
    const Pokemon::BdspStaticTemplate& tmpl,
    uint64_t intended_advance,
    uint64_t radius,
    const BdspObservedPokemon& observed
);


//  The same for a wild Pokemon. Each advance is checked against the species and level
//  its own encounter slot gives, so "observed" needs no base stats or level.
BdspHitIdentification identify_wild_hit_advance(
    const Pokemon::Xorshift128State& state,
    const Pokemon::BdspWildArea& area,
    const Pokemon::BdspLead& lead,
    const Pokemon::RngStatsDatabase& species,
    uint64_t intended_advance,
    uint64_t radius,
    const BdspObservedPokemon& observed
);


bool advances_between(
    const Pokemon::Xorshift128State& from,
    const Pokemon::Xorshift128State& to,
    uint64_t search_max,
    uint64_t& advances
);


bool consistent_with(
    const Pokemon::BdspPokemonResult& generated,
    const BdspObservedPokemon& observed
);


}
}
}
#endif
