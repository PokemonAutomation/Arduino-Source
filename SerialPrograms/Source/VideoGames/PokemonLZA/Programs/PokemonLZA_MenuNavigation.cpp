/*  Menu Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Functions to navigate main menu
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonTools/Async/InferenceRoutines.h"
// #include "CommonTools/VisualDetectors/BlackScreenDetector.h"
// #include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
// #include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
// #include "VideoGames/PokemonLZA/Inference/PokemonLZA_ButtonDetector.h"
// #include "VideoGames/PokemonLZA/Inference/PokemonLZA_SelectionArrowDetector.h"
// #include "VideoGames/PokemonLZA/Inference/PokemonLZA_DialogDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "NintendoSwitch/NintendoSwitch_ConsoleHandle.h"
#include "VideoGames/PokemonLZA/Inference/Boxes/PokemonLZA_BoxDetection.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_MainMenuDetector.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_OverworldPartySelectionDetector.h"
#include "PokemonLZA_MenuNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLZA{

void overworld_to_main_menu(ConsoleHandle& console, ProControllerContext& context){
    WallClock deadline = current_time() + std::chrono::seconds(120);
    while (current_time() < deadline){
        OverworldPartySelectionWatcher overworld(COLOR_RED, &console.overlay());
        MainMenuWatcher main_menu(COLOR_GREEN, &console.overlay());
        BoxWatcher box(COLOR_BLUE, &console.overlay());
        context.wait_for_all_requests();
        int ret = wait_until(
            console, context,
            std::chrono::seconds(30),
            {
                overworld,
                main_menu,
                box,
            }
        );
        context.wait_for(std::chrono::milliseconds(100));
        switch (ret){
        case 0:
            console.log_debug("Detected Overworld...");
            pbf_press_button(context, BUTTON_X, 160ms, 240ms);
            continue;
        case 1:
            console.log_debug("Detected Main Menu...");
            return;
        case 2:
            console.log_debug("Detected Box System...");
            pbf_press_button(context, BUTTON_B, 160ms, 240ms);
            continue;
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "overworld_to_main_menu(): No state detected after 30 seconds.",
                console
            );
        }
    }

    OperationFailedExceptionWithScreenshot::fire(
        ErrorReportMode::SEND_ERROR_REPORT,
        "overworld_to_main_menu(): Failed to enter box system after 2 minutes.",
        console
    );
}

void overworld_to_box_system(ConsoleHandle& console, ProControllerContext& context){
    WallClock deadline = current_time() + std::chrono::seconds(120);
    while (current_time() < deadline){
        OverworldPartySelectionWatcher overworld(COLOR_RED, &console.overlay());
        MainMenuWatcher main_menu(COLOR_GREEN, &console.overlay());
        BoxWatcher box(COLOR_BLUE, &console.overlay());
        context.wait_for_all_requests();
        int ret = wait_until(
            console, context,
            std::chrono::seconds(30),
            {
                overworld,
                main_menu,
                box,
            }
        );
        context.wait_for(std::chrono::milliseconds(100));
        switch (ret){
        case 0:
            console.log_debug("Detected Overworld...");
            pbf_press_button(context, BUTTON_X, 160ms, 240ms);
            continue;
        case 1:
            console.log_debug("Detected Main Menu...");
            pbf_press_button(context, BUTTON_A, 160ms, 240ms);
            continue;
        case 2:
            console.log_debug("Detected Box System...");
            return;
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "overworld_to_box_system(): No state detected after 30 seconds.",
                console
            );
        }
    }

    OperationFailedExceptionWithScreenshot::fire(
        ErrorReportMode::SEND_ERROR_REPORT,
        "overworld_to_box_system(): Failed to enter box system after 2 minutes.",
        console
    );
}

void box_system_to_overworld(ConsoleHandle& console, ProControllerContext& context){
    WallClock deadline = current_time() + std::chrono::seconds(120);
    while (current_time() < deadline){
        OverworldPartySelectionWatcher overworld(COLOR_RED, &console.overlay());
        MainMenuWatcher main_menu(COLOR_GREEN, &console.overlay());
        BoxWatcher box(COLOR_BLUE, &console.overlay());
        context.wait_for_all_requests();
        int ret = wait_until(
            console, context,
            std::chrono::seconds(30),
            {
                overworld,
                main_menu,
                box,
            }
            );
        context.wait_for(std::chrono::milliseconds(100));
        switch (ret){
        case 0:
            console.log_debug("Detected Overworld...");
            return;
        case 1:
            console.log_debug("Detected Main Menu...");
            pbf_press_button(context, BUTTON_B, 160ms, 240ms);
            continue;
        case 2:
            console.log_debug("Detected Box System...");
            pbf_press_button(context, BUTTON_B, 160ms, 240ms);
            continue;
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "overworld_to_box_system(): No state detected after 30 seconds.",
                console
            );
        }
    }

    OperationFailedExceptionWithScreenshot::fire(
        ErrorReportMode::SEND_ERROR_REPORT,
        "overworld_to_box_system(): Failed to exit box system after 2 minutes.",
        console
    );
}


}
}
}
