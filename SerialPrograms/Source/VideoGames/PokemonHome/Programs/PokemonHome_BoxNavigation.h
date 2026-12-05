/*  Home Box Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_BoxNavigation_H
#define PokemonAutomation_PokemonHome_BoxNavigation_H

#include <array>
#include <optional>
#include <vector>
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_CollectedPokemonInfo.h"
#include "Pokemon/Options/Pokemon_BoxSortingTable.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_SelectionArrowDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{

inline constexpr size_t MAX_HOME_BOXES = 300;

// Read current screen to find occupied and empty slots in the box.
// Returns the (row, col) index of the first pokemon (aka non-empty) slot in the box.
std::array<size_t, 2> find_occupied_slots_in_box(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::optional<Pokemon::CollectedPokemonInfo>>& boxes_data,
    const std::vector<Pokemon::SortingRule>& sort_preferences
);

// Read the current summary screen and assign various pokemon info into cur_pokemon_info
void read_summary_screen(
    SingleSwitchProgramEnvironment& env,
    Pokemon::CollectedPokemonInfo& cur_pokemon_info,
    Language ot_name_language = Language::None,
    Language home_language = Language::None
);

void print_boxes_data(
    const std::vector<std::optional<Pokemon::CollectedPokemonInfo>>& boxes_data, 
    SingleSwitchProgramEnvironment& env
);

// Backout of any menus to the box view.
void exit_menus(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

void switch_selection_mode(SingleSwitchProgramEnvironment& env, ProControllerContext& context, BoxSelectionMode desired_mode);

}
}
}
#endif
