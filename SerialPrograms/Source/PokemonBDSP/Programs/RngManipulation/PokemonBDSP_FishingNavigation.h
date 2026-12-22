/*  BDSP Fishing Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_FishingNavigation_H
#define PokemonAutomation_PokemonBDSP_FishingNavigation_H

#include <stdint.h>
#include <string>
#include <vector>
#include "CommonTools/Options/StringSelectOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_EncountersDatabase.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspFishingRod{
    OldRod,
    GoodRod,
    SuperRod,
};

//  What each rod finds.
struct RodInfo{
    const char* table;          //  its encounter table
    Pokemon::BdspEncounterType type;
    uint8_t bite_rate;          //  the chance of a bite, out of 100
};

RodInfo rod_info(BdspFishingRod rod);

//  Only the locations with fishing.
StringSelectDatabase make_fishing_locations_database();

//  The species in "slots", and Feebas if it can be fished.
StringSelectDatabase make_fishing_species_database(const std::vector<Pokemon::EncounterSlot>* slots, bool feebas);


//  Close the dialogue box, and open the registered item wheel.
bool open_item_wheel(SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure);

//  After the rod is picked from the item wheel, wait until something bites or nothing does.
//  "bite" says which.
bool wait_for_cast(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool& bite, std::string& failure
);

//  Hook a bite, and wait for "Landed a Pokemon!".
bool hook_bite(SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure);




}
}
}
#endif
