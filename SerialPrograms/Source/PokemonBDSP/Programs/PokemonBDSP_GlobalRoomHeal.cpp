/*  Heal the party using Global Room
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP_GlobalRoomHeal.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{



bool heal_by_global_room(VideoStream& stream, ProControllerContext& context){
    stream.overlay().add_log("Heal by Global Room", COLOR_WHITE);
    //  Go to union room menu.
    const Milliseconds overworld_to_room_delay = 1000ms;
    pbf_press_button(context, BUTTON_Y, 80ms, overworld_to_room_delay);

    //  Go to global room.
    pbf_press_dpad(context, DPAD_RIGHT, 80ms, 800ms);

    //  Press ZL until we are at:
    //    - "Would you like to enter the Global Room?" To select: "Yes" and other options.
    SelectionArrowFinder arrow(stream.overlay(), {0.50, 0.45, 0.20, 0.20}, COLOR_GREEN);
    int ret = run_until<ProControllerContext>(
        stream, context,
        [](ProControllerContext& context){
            for (int i = 0; i < 5; i++){
                pbf_press_button(context, BUTTON_ZL, 80ms, 1000ms);
            }
        },
        {{arrow}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "No selection arrow detected when using Global Room.",
            stream
        );
    }

    //  Select "Yes"
    pbf_press_button(context, BUTTON_ZL, 80ms, 1000ms);
    
    //  Then mash B to leave Union Room
    pbf_mash_button(context, BUTTON_B, 3200ms);

    context.wait_for_all_requests();
    stream.overlay().add_log("Heal complete", COLOR_WHITE);
    return true;
}



}
}
}
