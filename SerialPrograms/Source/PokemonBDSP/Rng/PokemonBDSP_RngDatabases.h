/*  BDSP RNG Databases
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Species data, encounter tables, and the dropdown lists made from them.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngDatabases_H
#define PokemonAutomation_PokemonBDSP_RngDatabases_H

#include <string>
#include <vector>
#include "Common/Cpp/Options/EnumDropdownDatabase.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_EncountersDatabase.h"
#include "Pokemon/Pokemon_RngStatsDatabase.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspGameVersion{
    BrilliantDiamond,
    ShiningPearl,
};

const EnumDropdownDatabase<BdspGameVersion>& BdspGameVersion_Database();

//  The 25 natures, by game index.
const IntegerEnumDropdownDatabase& bdsp_nature_database();


//  Base stats and gender ratios.
const Pokemon::RngStatsDatabase& bdsp_rng_stats();

//  The entry for one species. Throws if it has no data.
const Pokemon::RngStats& bdsp_species_stats(const std::string& slug);

const Pokemon::EncountersDatabase& bdsp_encounters(BdspGameVersion version);

//  The encounter slots of "type", such as "grass", at "location".
//  Returns nullptr if there are none.
const std::vector<Pokemon::EncounterSlot>* find_encounter_slots(
    BdspGameVersion version, const std::string& type, const std::string& location
);

//  The slots with each species' gender ratio. Throws if a species has no data.
Pokemon::BdspWildArea make_wild_area(
    Pokemon::BdspEncounterType type, const std::vector<Pokemon::EncounterSlot>& slots
);


//  The slug of the "Any" entry in make_slot_species_database().
const char* const BDSP_SPECIES_ANY = "any";

//  Feebas can be fished on a few tiles that change each day, in place of any slot.
const char* const BDSP_FEEBAS = "feebas";

//  Add a species with its name and sprite, unless it is already there.
void add_species_entry(StringSelectDatabase& database, const std::string& species);

//  "Any", then each species in "slots". Only "Any" if "slots" is nullptr.
StringSelectDatabase make_slot_species_database(const std::vector<Pokemon::EncounterSlot>* slots);


}
}
}
#endif
