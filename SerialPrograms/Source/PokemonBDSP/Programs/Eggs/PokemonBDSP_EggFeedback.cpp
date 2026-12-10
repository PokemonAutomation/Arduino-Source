/*  Egg Feedback
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/FrozenImageDetector.h"
#include "CommonTools/VisualDetectors/ImageMatchDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "PokemonBDSP_EggRoutines.h"
#include "PokemonBDSP_EggFeedback.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{



void hatch_egg(VideoStream& stream, ProControllerContext& context, std::chrono::minutes timeout){
    //  Spin until egg starts hatching.
    do{
        ShortDialogWatcher dialog;
        FrozenImageDetector frozen(COLOR_CYAN, {0, 0, 1, 0.5}, std::chrono::seconds(10), 20);
        if (dialog.detect(stream.video().snapshot())){
            break;
        }

        int ret = run_until<ProControllerContext>(
            stream, context,
            [timeout](ProControllerContext& context){
                egg_spin(context, false, timeout);
            },
            {
                {dialog},
                {frozen},
            }
        );
        switch (ret){
        case 0:
            stream.log("Egg is hatching!");
            break;
        case 1:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Frozen screen detected!",
                stream
            );
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "No hatch detected after " + std::to_string(timeout.count()) + " minutes of spinning.",
                stream
            );
        }
    }while (false);


    //  Hatch the egg.
    VideoSnapshot overworld = stream.video().snapshot();
//    overworld.save("test-0.png");
    {
        pbf_mash_button(context, BUTTON_B, 10000ms);
        context.wait_for_all_requests();

        ShortDialogWatcher dialog;
        int ret = wait_until(
            stream, context, std::chrono::seconds(30),
            {{dialog}}
        );
        if (ret < 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "End of hatch not detected after 30 seconds.",
                stream
            );
        }
        stream.log("Egg finished hatching.");
        pbf_mash_button(context, BUTTON_B, 1000ms);
    }

    //  Return to overworld.
    while (true){
        context.wait_for_all_requests();

        //  Wait for steady state and read it again.
        context.wait_for(std::chrono::milliseconds(200));
        ImageMatchWatcher matcher(overworld.frame, {0.10, 0.10, 0.80, 0.60}, 100);
        SelectionArrowFinder arrow(stream.overlay(), {0.50, 0.60, 0.30, 0.20}, COLOR_GREEN);
        int ret = wait_until(
            stream, context, std::chrono::seconds(30),
            {
                {matcher},
                {arrow},
            }
        );
        switch (ret){
        case 0:
            stream.log("Returned to overworld.");
            return;
        case 1:
            throw UserSetupError(stream.logger(), "Detected prompt. Please turn off nicknaming.");
        default:
            stream.log("Failed to detect overworld after 30 seconds. Did day/night change?", COLOR_RED);
//            pbf_mash_button(context, BUTTON_ZL, 30000ms);
            return;
        }
    }
}
void hatch_party(VideoStream& stream, ProControllerContext& context, size_t eggs){
    for (size_t c = 0; c < eggs; c++){
        hatch_egg(stream, context);
    }
}

void withdraw_1st_column_from_overworld(VideoStream& stream, ProControllerContext& context){
    const Milliseconds BOX_SCROLL_DELAY = GameSettings::instance().BOX_SCROLL_DELAY0;
    const Milliseconds BOX_PICKUP_DROP_DELAY = GameSettings::instance().BOX_PICKUP_DROP_DELAY0;
    overworld_to_box(stream, context);
    pbf_press_button(context, BUTTON_Y, 160ms, 400ms);
    pbf_press_button(context, BUTTON_Y, 160ms, 400ms);
    pickup_column(context);
    pbf_move_right_joystick(context, {-1, 0}, 160ms, BOX_SCROLL_DELAY);
    pbf_move_right_joystick(context, {0, -1}, 160ms, BOX_SCROLL_DELAY);
    pbf_press_button(context, BUTTON_ZL, 160ms, BOX_PICKUP_DROP_DELAY);
    box_to_overworld(stream, context);
}



void release(VideoStream& stream, ProControllerContext& context){
    pbf_press_button(context, BUTTON_ZL, 160ms, 400ms);
    pbf_move_right_joystick(context, {0, +1}, 160ms, 240ms);
    pbf_move_right_joystick(context, {0, +1}, 160ms, 240ms);
    pbf_press_button(context, BUTTON_ZL, 160ms, 840ms);
    pbf_move_right_joystick(context, {0, -1}, 160ms, 240ms);

    ShortDialogDetector detector;
    for (size_t c = 0; c < 3; c++){
        context.wait_for_all_requests();
        if (!detector.detect(stream.video().snapshot())){
            return;
        }
        pbf_press_button(context, BUTTON_ZL, 160ms, 840ms);
    }
    OperationFailedExceptionWithScreenshot::fire(
        ErrorReportMode::SEND_ERROR_REPORT,
        "Unexpected dialogs when releasing.",
        stream
    );
}





}
}
}
