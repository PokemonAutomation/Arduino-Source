/*  Regi Routines
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/PrettyPrint.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonSwSh_ShinyHunt-Regi.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonSwSh{


void move_to_corner(
    Logger& logger, ProControllerContext& context,
    bool correction, Milliseconds TRANSITION_DELAY
){
    if (correction){
        logger.info("Performing auto-correction.");
        //  Move down to building exit and exit.
        pbf_move_left_joystick(context, {0, -1}, 4000ms, TRANSITION_DELAY);
        pbf_move_left_joystick(context, {0, -1}, 2400ms, TRANSITION_DELAY);

        //  Navigate back into the corner.
        pbf_move_left_joystick(context, {+1, +0.5}, 1600ms, 0ms);
        pbf_move_left_joystick(context, {-0.062, +1}, 2000ms, 0ms);
        pbf_move_left_joystick(context, {+1, +0.219}, 1200ms, 80ms);
    }else{
        //  Move to corner.
        pbf_move_left_joystick(context, {+1, +0.219}, 2400ms, 80ms);
    }
}


void regirock(ProControllerContext& context){
    pbf_move_left_joystick(context, {-1, -0.819}, 1352ms, 0ms);
    pbf_move_left_joystick(context, {0, -1}, 1080ms, 0ms);
    pbf_move_left_joystick(context, {-1, 0}, 872ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 1120ms, 0ms);
    pbf_move_left_joystick(context, {+0.772, -1}, 720ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 160ms, 0ms);
    pbf_mash_button(context, BUTTON_A, 5000ms);
    pbf_move_left_joystick(context, {0, +1}, 1600ms, 0ms);
}
void regice(ProControllerContext& context){
    pbf_move_left_joystick(context, {-0.375, -1}, 1456ms, 0ms);
    pbf_move_left_joystick(context, {-1, 0}, 912ms, 0ms);
    pbf_move_left_joystick(context, {0, -1}, 448ms, 0ms);
    pbf_move_left_joystick(context, {-0.75, +1}, 608ms, 0ms);
    pbf_move_left_joystick(context, {-1, 0}, 432ms, 0ms);
    pbf_move_left_joystick(context, {+1, +0.469}, 1224ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 160ms, 0ms);
    pbf_mash_button(context, BUTTON_A, 5000ms);
    pbf_move_left_joystick(context, {0, +1}, 1360ms, 0ms);
}
void registeel(ProControllerContext& context){
    pbf_move_left_joystick(context, {-1, -0.819}, 1352ms, 0ms);
    pbf_move_left_joystick(context, {+0.5, -1}, 512ms, 0ms);
    pbf_move_left_joystick(context, {-0.5, -1}, 512ms, 0ms);
    pbf_move_left_joystick(context, {-1, 0}, 880ms, 0ms);
    pbf_move_left_joystick(context, {-0.5, +1}, 544ms, 0ms);
    pbf_move_left_joystick(context, {+0.5, +1}, 528ms, 0ms);
    pbf_move_left_joystick(context, {+0.803, -1}, 720ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 400ms, 0ms);
    pbf_mash_button(context, BUTTON_A, 5000ms);
    pbf_move_left_joystick(context, {0, +1}, 2000ms, 0ms);
}
void regieleki(ProControllerContext& context){
    pbf_move_left_joystick(context, {-0.875, -1}, 1296ms, 0ms);
    pbf_move_left_joystick(context, {-0.5, -1}, 416ms, 0ms);
    pbf_move_left_joystick(context, {+0.567, -1}, 416ms, 0ms);
    pbf_move_left_joystick(context, {-1, +0.609}, 976ms, 0ms);
    pbf_move_left_joystick(context, {-1, -0.614}, 744ms, 0ms);
    pbf_move_left_joystick(context, {+0.63, +1}, 624ms, 0ms);
    pbf_move_left_joystick(context, {-0.531, +1}, 640ms, 0ms);
    pbf_mash_button(context, BUTTON_A, 5000ms);
    pbf_move_left_joystick(context, {+0.693, +1}, 1360ms, 0ms);
}
void regidrago(ProControllerContext& context){
    pbf_move_left_joystick(context, {-0.875, -1}, 1280ms, 0ms);
    pbf_move_left_joystick(context, {-0.438, -1}, 400ms, 0ms);
    pbf_move_left_joystick(context, {-0.625, -1}, 848ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 384ms, 0ms);
    pbf_move_left_joystick(context, {-1, +0.562}, 480ms, 0ms);
    pbf_move_left_joystick(context, {-0.5, +1}, 480ms, 0ms);
    pbf_move_left_joystick(context, {+1, -0.189}, 640ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 160ms, 0ms);
    pbf_mash_button(context, BUTTON_A, 5000ms);
    pbf_move_left_joystick(context, {0, +1}, 1440ms, 0ms);
}

void run_regi_light_puzzle(
    Logger& logger, ProControllerContext& context,
    RegiGolem regi, uint64_t encounter
){
    switch (regi){
    case RegiGolem::Regirock:
        regirock(context);
        logger.info("Starting Regirock Encounter: " + tostr_u_commas(encounter + 1));
        break;
    case RegiGolem::Regice:
        regice(context);
        logger.info("Starting Regice Encounter: " + tostr_u_commas(encounter + 1));
        break;
    case RegiGolem::Registeel:
        registeel(context);
        logger.info("Starting Registeel Encounter: " + tostr_u_commas(encounter + 1));
        break;
    case RegiGolem::Regieleki:
        regieleki(context);
        logger.info("Starting Regieleki Encounter: " + tostr_u_commas(encounter + 1));
        break;
    case RegiGolem::Regidrago:
        regidrago(context);
        logger.info("Starting Regidrago Encounter: " + tostr_u_commas(encounter + 1));
        break;
    }
}


}
}
}

