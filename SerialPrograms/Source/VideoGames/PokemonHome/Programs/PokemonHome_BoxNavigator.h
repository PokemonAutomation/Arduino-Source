/*  Pokemon Home Box Navigator
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_BoxNavigator_H
#define PokemonAutomation_PokemonHome_BoxNavigator_H

#include "Common/Cpp/Time.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_BoxCursor.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_BoxNumberReader.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonHome{

// Read the one-based current box and storage capacity in HOME Box View.
[[nodiscard]] BoxNumber read_current_box(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

// Start and finish in HOME Box View, with or without a Pokemon in hand.
// Coordinates are zero-based. Throws if the destination cannot be verified.
void navigate_to_box_slot(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    const Pokemon::BoxCursor& destination
);

// In Normal selection mode, pick up and place a Pokemon, verifying the hand state.
void move_box_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const Pokemon::BoxCursor& source, const Pokemon::BoxCursor& destination, Milliseconds game_delay
);

void add_tests_BoxNavigator(UnitTestDatabase& database);

}
}
}
#endif
