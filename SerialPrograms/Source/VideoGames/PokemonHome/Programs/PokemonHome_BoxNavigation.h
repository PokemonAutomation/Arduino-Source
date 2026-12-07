/*  Home Box Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_BoxNavigation_H
#define PokemonAutomation_PokemonHome_BoxNavigation_H

#include <initializer_list>
#include <optional>
#include <vector>
#include "Common/Cpp/Time.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_CollectedPokemonInfo.h"
#include "Pokemon/Options/Pokemon_BoxSortingTable.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_SelectionArrowDetector.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonHome{

inline constexpr size_t MAX_HOME_BOXES = 300;

// Scan a consecutive range of HOME boxes. The starting box index is zero-based.
std::vector<std::optional<Pokemon::CollectedPokemonInfo>> scan_box_range(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    size_t first_box, size_t box_count, Milliseconds game_delay,
    const std::vector<Pokemon::SortingRule>& sort_preferences,
    Language ot_name_language, Language home_language
);

struct BoxSortRange{
    size_t first_box;
    const std::vector<std::optional<Pokemon::CollectedPokemonInfo>>& expected;
};

// Rescan all ranges and report every mismatched slot before throwing.
void verify_box_sort(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::initializer_list<BoxSortRange> ranges, Milliseconds game_delay,
    const std::vector<Pokemon::SortingRule>& sort_preferences,
    Language ot_name_language, Language home_language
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

void add_tests_BoxSortVerification(UnitTestDatabase& database);

}
}
}
#endif
