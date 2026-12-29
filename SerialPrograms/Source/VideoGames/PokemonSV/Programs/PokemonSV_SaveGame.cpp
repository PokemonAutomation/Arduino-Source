/*  Save Game
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/Tools/ErrorDumper.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "VideoGames/PokemonSV/Inference/PokemonSV_MainMenuDetector.h"
#include "VideoGames/PokemonSV/Inference/Dialogs/PokemonSV_DialogDetector.h"
#include "VideoGames/PokemonSV/Inference/Overworld/PokemonSV_OverworldDetector.h"
#include "PokemonSV_SaveGame.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonSV{





void save_game_from_menu(
    const ProgramInfo& info,
    VideoStream& stream, ProControllerContext& context
){
    save_game_from_menu_or_overworld(info, stream, context, false);
}

void save_game_from_overworld(
    const ProgramInfo& info,
    VideoStream& stream, ProControllerContext& context
){
    save_game_from_menu_or_overworld(info, stream, context, true);
}



void save_game_from_menu_or_overworld(
    const ProgramInfo& info,
    VideoStream& stream, ProControllerContext& context,
    bool return_to_overworld
){
    context.wait_for_all_requests();
    stream.log("Saving game...");
    stream.overlay().add_log("Save game", COLOR_YELLOW);
    WallClock start = current_time();
    bool saved = false;
    while (true){
        if (current_time() - start > std::chrono::minutes(5)){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "save_game_from_menu_or_overworld(): Failed to save game after 5 minutes.",
                stream
            );
        }

        OverworldWatcher overworld(stream.logger(), COLOR_CYAN);
        MainMenuWatcher menu(COLOR_RED);
        GradientArrowWatcher confirmation(COLOR_YELLOW, GradientArrowType::RIGHT, {0.72, 0.55, 0.05, 0.08});
        AdvanceDialogWatcher finished(COLOR_GREEN);
        context.wait_for_all_requests();

        int ret = wait_until(
            stream, context,
            std::chrono::seconds(60),
            {overworld, menu, confirmation, finished}
        );
        context.wait_for(std::chrono::milliseconds(100));
        switch (ret){
        case 0:
            stream.log("Detected overworld.");
            if (saved && return_to_overworld){
                return;
            }
            pbf_press_button(context, BUTTON_X, 160ms, 840ms);
            continue;
        case 1:
            if (!saved){
                stream.log("Detected main menu. Saving game...");
                pbf_press_button(context, BUTTON_R, 160ms, 840ms);
                continue;
            }
            if (return_to_overworld){
                pbf_press_button(context, BUTTON_B, 160ms, 840ms);
                continue;
            }
            return;
        case 2:
            stream.log("Detected save confirmation prompt.");
            pbf_press_button(context, BUTTON_A, 160ms, 840ms);
            continue;
        case 3:
            stream.log("Detected save finished dialog.");
            pbf_press_button(context, BUTTON_B, 160ms, 840ms);
            saved = true;
            continue;
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "save_game_from_menu_or_overworld(): No recognized state after 60 seconds.",
                stream
            );
        }





    }

}


void save_game_tutorial(
    const ProgramInfo& info,
    VideoStream& stream, ProControllerContext& context
){
    stream.log("Save game from tutorial. Open the menu.");
    context.wait_for_all_requests();
    
    //  open the menu.
    MainMenuWatcher menu(COLOR_RED);
    int ret0 = run_until<ProControllerContext>(
        stream, context,
        [](ProControllerContext& context){
            pbf_wait(context, 4000ms); //  avoiding pressing X if menu already open
            for (size_t i = 0; i < 10; i++){
                pbf_press_button(context, BUTTON_X, 160ms, 4000ms);
            }
        },
        {menu}
    );
    if (ret0 != 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to open menu!",
            stream
        );
    }    

    save_game_from_menu(info, stream, context);
    pbf_mash_button(context, BUTTON_B, 1600ms);

}




}
}
}
