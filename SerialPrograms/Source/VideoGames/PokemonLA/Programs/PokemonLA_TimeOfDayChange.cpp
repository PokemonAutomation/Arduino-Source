/*  Time of Day Change
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "VideoGames/PokemonLA/Inference/Objects/PokemonLA_DialogYellowArrowDetector.h"
#include "PokemonLA_TimeOfDayChange.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLA{


void change_time_of_day_at_tent(
    VideoStream& stream, ProControllerContext& context,
    TimeOfDay target_time,
    Camp camp
){
    stream.overlay().add_log("Change time to " + std::string(TIME_OF_DAY_NAMES[int(target_time)]), COLOR_WHITE);
    //  Move to the tent
    switch (camp)
    {
    case Camp::FIELDLANDS_FIELDLANDS:
        pbf_move_left_joystick(context, {-0.18, +1}, 1760ms, 160ms);
        break;
    
    case Camp::FIELDLANDS_HEIGHTS:
        pbf_move_left_joystick(context, {-0.258, +1}, 2000ms, 160ms);
        break;
    
    case Camp::MIRELANDS_MIRELANDS:
        pbf_move_left_joystick(context, {-0.453, +1}, 1440ms, 160ms);
        break;
    
    case Camp::MIRELANDS_BOGBOUND:
        pbf_move_left_joystick(context, {-0.453, +1}, 1360ms, 160ms);
        break;
    
    case Camp::COASTLANDS_BEACHSIDE:
        pbf_move_left_joystick(context, {-0.219, +1}, 1040ms, 160ms);
        break;
    
    case Camp::COASTLANDS_COASTLANDS:
        pbf_move_left_joystick(context, {-0.414, +1}, 1280ms, 160ms);
        break;
    
    case Camp::HIGHLANDS_HIGHLANDS:
        pbf_move_left_joystick(context, {-0.258, +1}, 1520ms, 160ms);
        break;
    
    case Camp::HIGHLANDS_MOUNTAIN:
        pbf_move_left_joystick(context, {-0.531, +1}, 1520ms, 160ms);
        break;
    
    case Camp::HIGHLANDS_SUMMIT:
        pbf_move_left_joystick(context, {-0.219, +1}, 1760ms, 160ms);
        break;
    
    case Camp::ICELANDS_SNOWFIELDS:
        pbf_move_left_joystick(context, {-0.375, +1}, 1200ms, 160ms);
        break;

    case Camp::ICELANDS_ICEPEAK:
        pbf_move_left_joystick(context, {-0.141, +1}, 1760ms, 160ms);
        break;
    }

    //  Press A to interact with tent
    pbf_press_button(context, BUTTON_A, 240ms, 240ms);
    context.wait_for_all_requests();

    const bool stop_on_detected = true;
    DialogYellowArrowDetector yellow_arrow_detector(stream.logger(), stream.overlay(), stop_on_detected);

    context.wait_for_all_requests();
    //  Wait for the dialog box to show up
    int ret = wait_until(
        stream, context, std::chrono::seconds(5), {{yellow_arrow_detector}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Did not interact with a tent.",
            stream
        );
    }

    //  Press A to clear the dialog box, and show the time menu
    // pbf_wait(context, 40);
    pbf_press_button(context, BUTTON_A, 240ms, 640ms);
    stream.log_info("Change time of day to " + std::string(TIME_OF_DAY_NAMES[int(target_time)]));

    //  Move down the menu to find the target time

    int num_movements = (int)target_time;
    DpadPosition dpad_dir = DPAD_DOWN;
    if (target_time == TimeOfDay::MIDNIGHT){
        num_movements = 2;
        dpad_dir = DPAD_UP;
    }
    for (int i = 0; i < num_movements; i++){
        pbf_press_dpad(context, dpad_dir, 240ms, 560ms);
    }

    //  Press A to start resting
    pbf_press_button(context, BUTTON_A, 240ms, 800ms);
    context.wait_for_all_requests();

    //  Wait for the dialog box to show up
    ret = wait_until(
        stream, context, std::chrono::seconds(30), {{yellow_arrow_detector}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to stand up after resting in a tent.",
            stream
        );
    }

    //  Press A again to clear the dialog box
    pbf_press_button(context, BUTTON_A, 240ms, 800ms);

    context.wait_for_all_requests();
}



}
}
}
