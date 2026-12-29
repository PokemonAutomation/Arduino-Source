/*  Collected Pokemon Info
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_CollectedPokemonInfo_H
#define PokemonAutomation_Pokemon_CollectedPokemonInfo_H

#include <cstdint>
#include <string>
#include <optional>
#include <vector>
#include <ostream>
#include "Pokemon/Options/Pokemon_StatsHuntFilter.h"
#include "Pokemon/Options/Pokemon_BoxSortingTable.h"
#include "Pokemon_OriginMarks.h"
#include "Pokemon_RegionalDex.h"
#include "Pokemon_Types.h"

namespace PokemonAutomation{
namespace Pokemon{


struct CollectedPokemonInfo{
    const std::vector<SortingRule>* preferences;

    // When adding any new member here, do not forget to modify the functions below (ctrl-f "new struct members")
    uint16_t national_dex_number = 0;
    RegionalDex regional_dex = RegionalDex::NONE;
    uint16_t regional_dex_number = 0;
    std::string name_slug = "";
    std::string nature = "";
    std::string ability = "";
    bool shiny = false;
    bool gmax = false;
    bool alpha = false;
    std::string ball_slug = "";
    StatsHuntGenderFilter gender = StatsHuntGenderFilter::Genderless;
    uint32_t ot_id = 0; //  original trainer ID
    std::string ot_name = ""; //  original trainer name
    PokemonType primary_type = PokemonType::NONE;
    PokemonType secondary_type = PokemonType::NONE;
    PokemonTeraType tera_type = PokemonTeraType::NONE;
    OriginMark origin_mark = OriginMark::NONE;
    std::string language_of_origin = "";
    uint8_t level = 0; //  0 when not read by the program.
};

bool operator==(const CollectedPokemonInfo& lhs, const CollectedPokemonInfo& rhs);

//  Sort two pokemon slot. "Smaller" pokemon is placed closer to front.
//  If a slot is empty, it is always larger than non-empty slot so all the empty slots are at end after sorting.
//  For two pokemon, check each preference rule. If we cannot determine the order based on the first rule, go
//  to the second rule, and so on.
//  Available rules:
//    - National Dex number: smaller number should be at front.
//    - Regional Dex number: compare the regional dex first, then the number within that dex.
//    - Level: lower level should be at front.
//    - Shiny: shiny pokemon should be at front.
//    - Gigantamax: Gigantamax pokemon should be at front.
//    - Alpha: Alpha pokemon should be at front.
//    - Ball slug: pokemon with a ball slug that's smaller in the alphabetical order should be at front.
//    - Gender: Male should be at front, then comes female, and genderless is last
//  Each rule type also has a "reverse" which if true, reverses above ordering for that rule type.
//  If user does not give a preference ruleset, sort by dex number.
bool operator<(const std::optional<CollectedPokemonInfo>& lhs, const std::optional<CollectedPokemonInfo>& rhs);

//  Print pokemon info into ostream.
//  If empty, return "(empty)". Otherwise, "(dex: 1: bulbasaur shiny:...)"
std::ostream& operator<<(std::ostream& os, const std::optional<CollectedPokemonInfo>& pokemon);

//  Create short info of a pokemon for overlay log display
std::string create_overlay_info(const CollectedPokemonInfo& pokemon);

//  save boxes of pokemon info to a JSON file
void save_boxes_data_to_json(
    const std::vector<std::optional<CollectedPokemonInfo>>& boxes_data,
    const std::string& json_path
);


}
}
#endif
