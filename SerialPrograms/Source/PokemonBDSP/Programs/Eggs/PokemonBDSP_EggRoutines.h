/*  Egg Routines
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EggRoutines_H
#define PokemonAutomation_PokemonBDSP_EggRoutines_H

#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


void egg_spin(ProControllerContext& context, bool press_A, Milliseconds duration);

void pickup_column(ProControllerContext& context);
void party_to_column(ProControllerContext& context, uint8_t column);
void column_to_party(ProControllerContext& context, uint8_t column);

void withdraw_1st_column_from_overworld(ProControllerContext& context);
void deposit_party_to_column(ProControllerContext& context, uint8_t column);
void swap_party(ProControllerContext& context, uint8_t current_column);

//  In the box, move the party member in "slot" to "row" and "column" of the current box.
//  All three count from 0, and slot 0 is the lead, which cannot be moved.
void deposit_party_slot_to_coordinate(
    ProControllerContext& context, uint8_t slot, uint8_t row, uint8_t column
);


}
}
}
#endif
