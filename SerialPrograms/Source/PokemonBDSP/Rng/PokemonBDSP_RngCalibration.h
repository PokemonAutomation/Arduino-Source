/*  BDSP RNG Calibration
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngCalibration_H
#define PokemonAutomation_PokemonBDSP_RngCalibration_H

#include <stdint.h>
#include <string>
#include <vector>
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


struct BdspActualAdvance{
    bool success = false;
    uint64_t advance = 0;
    int64_t offset = 0;
    size_t candidates = 0;
    std::string failure_reason;
};


BdspActualAdvance identify_actual_advance(
    const Pokemon::Xorshift128State& state,
    const Pokemon::BdspStaticTemplate& tmpl,
    uint64_t intended_advance,
    uint64_t radius,
    const BdspObservedPokemon& observed,
    uint8_t synchronize_nature = Pokemon::BDSP_NO_SYNCHRONIZE
);


//  The same for a wild Pokemon.
//  Each advance is checked against the species and level its own encounter slot gives,
//  so "observed" needs no base stats or level.
BdspActualAdvance identify_wild_actual_advance(
    const Pokemon::Xorshift128State& state,
    const Pokemon::BdspWildArea& area,
    const Pokemon::BdspLead& lead,
    const Pokemon::RngStatsDatabase& species,
    uint64_t intended_advance,
    uint64_t radius,
    const BdspObservedPokemon& observed
);


//  Fishing: reeling in makes the Pokemon like a static one, with no fixed IVs or ability.
Pokemon::BdspStaticTemplate fishing_reel_template(
    const Pokemon::RngStatsDatabase& species, const std::string& slug
);

//  An advance whose reel-in rolls fit what was read.
struct FishingStatsMatch{
    uint64_t advance = 0;
    std::string species;
    uint8_t level = 1;
    Pokemon::BdspPokemonResult pokemon;
};

//  The advances from "first" to "last" whose reel-in rolls fit what was read,
//  for any species and level in "area", and Feebas if "feebas" is set.
//  Sorted by advance.
std::vector<FishingStatsMatch> find_fishing_matches(
    const Pokemon::Xorshift128State& state,
    const Pokemon::BdspWildArea& area, bool feebas,
    const Pokemon::RngStatsDatabase& species,
    uint64_t first, uint64_t last,
    const BdspObservedPokemon& observed,
    uint8_t synchronize_nature
);


bool advances_between(
    const Pokemon::Xorshift128State& from,
    const Pokemon::Xorshift128State& to,
    uint64_t search_max,
    uint64_t& advances
);


//  Whether the nature or any of the stats were read.
//  Without them, nearly every advance fits.
bool anything_read(const BdspObservedPokemon& observed);

bool consistent_with(
    const Pokemon::BdspPokemonResult& generated,
    const BdspObservedPokemon& observed
);


}
}
}
#endif
