/*  Region Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/Tools/ErrorDumper.h"
#include "CommonFramework/Tools/ProgramEnvironment.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "VideoGames/PokemonLA/Inference/Objects/PokemonLA_ButtonDetector.h"
#include "VideoGames/PokemonLA/Inference/Objects/PokemonLA_ArcPhoneDetector.h"
#include "VideoGames/PokemonLA/Inference/Map/PokemonLA_MapDetector.h"
#include "VideoGames/PokemonLA/Inference/Map/PokemonLA_SelectedRegionDetector.h"
#include "VideoGames/PokemonLA/PokemonLA_Settings.h"
#include "VideoGames/PokemonLA/PokemonLA_TravelLocations.h"
#include "VideoGames/PokemonLA/Programs/PokemonLA_EscapeFromAttack.h"
#include "PokemonLA_RegionNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLA{



void goto_professor(Logger& logger, ProControllerContext& context, Camp camp){
    switch (camp){
    case Camp::FIELDLANDS_FIELDLANDS:
        pbf_move_left_joystick(context, {+1, +1}, 1000ms, 0ms);
        return;
    case Camp::FIELDLANDS_HEIGHTS:
        pbf_move_left_joystick(context, {+0.882, +1}, 1600ms, 0ms);
        return;
    case Camp::MIRELANDS_MIRELANDS:
        pbf_move_left_joystick(context, {+1, +0.5}, 1280ms, 0ms);
        return;
    case Camp::MIRELANDS_BOGBOUND:
        pbf_move_left_joystick(context, {+1, +0.5}, 1120ms, 0ms);
        return;
    case Camp::COASTLANDS_BEACHSIDE:
        pbf_move_left_joystick(context, {+1, +0.25}, 1000ms, 0ms);
        return;
    case Camp::COASTLANDS_COASTLANDS:
        pbf_move_left_joystick(context, {+1, +0.625}, 840ms, 0ms);
        return;
    case Camp::HIGHLANDS_HIGHLANDS:
        pbf_move_left_joystick(context, {+1, +0.5}, 1408ms, 0ms);
        return;
    case Camp::HIGHLANDS_MOUNTAIN:
        pbf_move_left_joystick(context, {+1, +0.75}, 1000ms, 0ms);
        return;
    case Camp::HIGHLANDS_SUMMIT:
        pbf_move_left_joystick(context, {+1, +1}, 1000ms, 0ms);
        return;
    case Camp::ICELANDS_SNOWFIELDS:
        pbf_move_left_joystick(context, {+1, +0.562}, 1000ms, 0ms);
        return;
    case Camp::ICELANDS_ICEPEAK:
        pbf_move_left_joystick(context, {+1, +0.625}, 600ms, 0ms);
        return;
    default:
        throw InternalProgramError(
            &logger, PA_CURRENT_FUNCTION,
            "Unknown Camp: " + std::to_string((int)camp)
        );
    }
}
void from_professor_return_to_jubilife(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context
){
    ButtonDetector button_detector0(
        stream.logger(), stream.overlay(),
        ButtonType::ButtonA, ImageFloatBox(0.500, 0.578, 0.300, 0.043),
        std::chrono::milliseconds(200), true
    );
    ButtonDetector button_detector1(
        stream.logger(), stream.overlay(),
        ButtonType::ButtonA, ImageFloatBox(0.500, 0.621, 0.300, 0.043),
        std::chrono::milliseconds(200), true
    );
    ButtonDetector bottom_B(
        stream.logger(), stream.overlay(),
        ButtonType::ButtonB, ImageFloatBox(0.900, 0.955, 0.080, 0.045),
        std::chrono::milliseconds(100), true
    );
    while (true){
        context.wait_for_all_requests();
        int ret = run_until<ProControllerContext>(
            stream, context,
            [](ProControllerContext& context){
                for (size_t c = 0; c < 20; c++){
                    pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
                }
            },
            {
                {button_detector0},
                {button_detector1},
                {bottom_B}
            }
        );
        context.wait_for(std::chrono::milliseconds(500));
        switch (ret){
        case 0:
            stream.log_debug("Detected return option...");
            pbf_press_dpad(context, DPAD_DOWN, 160ms, 840ms);
            mash_A_to_change_region(env, stream, context);
            return;
        case 1:
            stream.log_debug("Detected report research option...");
            pbf_press_button(context, BUTTON_A, 160ms, 1000ms);
            break;
        case 2:
            stream.log_info("Backing out of Pokedex...");
            pbf_mash_button(context, BUTTON_B, 160ms);
            break;
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Did not detect option to return to Jubilife.",
                stream
            );
        }
    }
}


void mash_A_to_enter_sub_area(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context
){
    BlackScreenOverWatcher black_screen0(COLOR_RED, {0.2, 0.2, 0.6, 0.6}, 100, 10);
    int ret = run_until<ProControllerContext>(
        stream, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_A, 7000ms);
        },
        {{black_screen0}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to load into sub area after 7 seconds.",
            stream
        );
    }

    stream.log_info("Loaded into sub area...");
    context.wait_for(std::chrono::milliseconds(200));
}


void mash_A_to_change_region(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context
){
    context.wait_for_all_requests();

#if 0
    stream.log_info("Waiting for loading screen...");
    BlackScreenOverWatcher black_screen0;
    int ret = run_until<ProControllerContext>(
        stream, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_A, GameSettings::instance().LOAD_REGION_TIMEOUT);
        },
        {{black_screen0}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            stream, ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to load into region after timeout."
        );
    }
    context.wait_for(std::chrono::milliseconds(1000));
#endif

    {
        stream.log_info("Waiting for end of loading screen...");
        BlackScreenOverWatcher black_screen1a(COLOR_RED, {0.20, 0.02, 0.60, 0.05});
        BlackScreenOverWatcher black_screen1b(COLOR_RED, {0.20, 0.93, 0.60, 0.05});
        int ret = run_until<ProControllerContext>(
            stream, context,
            [](ProControllerContext& context){
                pbf_mash_button(context, BUTTON_A, GameSettings::instance().LOAD_REGION_TIMEOUT0);
            },
            {
                {black_screen1a},
                {black_screen1b},
            }
        );
        if (ret < 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Failed to load into region after timeout.",
                stream
            );
        }
    }
    {
        stream.log_info("Waiting for overworld...");
        ArcPhoneDetector phone(stream.logger(), stream.overlay(), std::chrono::milliseconds(250), true);
        int ret = wait_until(
            stream, context,
            GameSettings::instance().LOAD_REGION_TIMEOUT0,
            {phone}
        );
        if (ret < 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Failed to load into region after timeout.",
                stream
            );
        }
    }

    stream.log_info("Loaded into map...");
    context.wait_for(GameSettings::instance().POST_WARP_DELAY0);
}


void open_travel_map_from_jubilife(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context,
    bool fresh_from_reset
){
    pbf_move_left_joystick(context, {0, -1}, 1600ms, 0ms);
    MapDetector detector;
    int ret = run_until<ProControllerContext>(
        stream, context,
        [](ProControllerContext& context){
            for (size_t c = 0; c < 10; c++){
                pbf_press_button(context, BUTTON_A, 160ms, 840ms);
            }
        },
        {{detector}}
    );
    if (ret < 0){
        if (fresh_from_reset){
            throw UserSetupError(
                stream.logger(),
                "Map not detected after reset.\n"
                "Make sure you save your game in Jubilife with your back facing the gate."
            );
        }else{
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Map not detected after 10 x A presses.",
                stream
            );
        }
    }
    stream.log_info("Found map!");
}


void goto_camp_from_jubilife(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context,
    const TravelLocation& location,
    bool fresh_from_reset
){
    stream.overlay().add_log("Travel to " + std::string(MAP_REGION_NAMES[int(location.region)]));
    //  Move backwards and talk to guard to open the map.
    context.wait_for_all_requests();
    open_travel_map_from_jubilife(env, stream, context, fresh_from_reset);
    context.wait_for(std::chrono::milliseconds(500));

    DpadPosition direction = location.region < MapRegion::HIGHLANDS ? DPAD_RIGHT : DPAD_LEFT;
    if (location.region == MapRegion::JUBILIFE){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            std::string("Should not choose Jubilife Village as destination when leaving camp"),
            stream
        );
    }

    //  Move to region.
    MapRegion current_region = MapRegion::NONE;
    for (size_t c = 0; c < 10; c++){
        current_region = detect_selected_region(stream, context);
        if (current_region == location.region){
            break;
        }
        pbf_press_dpad(context, direction, 160ms, 320ms);
        context.wait_for_all_requests();
    }
    if (current_region != location.region){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            std::string("Unable to find: ") + location.display,
            stream
        );
    }

    if (location.warp_slot != 0){
        pbf_press_button(context, BUTTON_A, 160ms, 840ms);
        for (size_t c = 0; c < location.warp_slot; c++){
            pbf_press_dpad(context, DPAD_DOWN, 160ms, 240ms);
        }
    }

    //  Enter the region.
    mash_A_to_change_region(env, stream, context);

    if (location.warp_sub_slot == 0){
        //  The destination is a camp.
        //  No need to do a warp in the region.
        return;
    }

    //  The destination is not a camp.
    //  It's a settlement or arena that requires another warp:

    //  Open the map.
    pbf_press_button(context, BUTTON_MINUS, 160ms, 240ms);
    {
        MapDetector detector;
        int ret = wait_until(
            stream, context,
            std::chrono::seconds(5),
            {{detector}}
        );
        if (ret < 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Map not detected after 5 seconds.",
                stream
            );
        }
        stream.log_info("Found map!");
        context.wait_for(std::chrono::milliseconds(500));
    }

    //  Warp to sub-camp.
    pbf_press_button(context, BUTTON_X, 160ms, 240ms);
    {
        ButtonDetector detector(
            stream.logger(), stream.overlay(),
            ButtonType::ButtonA,
            {0.55, 0.40, 0.20, 0.40},
            std::chrono::milliseconds(200), true
        );
        int ret = wait_until(
            stream, context,
            std::chrono::seconds(2),
            {{detector}}
        );
        if (ret < 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Unable to fly. Are you under attack?",
                stream
            );
        }
    }
    pbf_wait(context, 400ms);
    for (size_t c = 0; c < location.warp_sub_slot; c++){
        const DpadPosition dir = (location.reverse_sub_menu_direction ? DPAD_UP : DPAD_DOWN);
        pbf_press_dpad(context, dir, 160ms, 240ms);
    }
    pbf_mash_button(context, BUTTON_A, 1000ms);

    BlackScreenOverWatcher black_screen(COLOR_RED, {0.1, 0.1, 0.8, 0.6});
    int ret = wait_until(
        stream, context,
        std::chrono::seconds(20),
        {{black_screen}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to fly to camp after 20 seconds.",
            stream
        );
    }
    stream.log_info("Arrived at sub-camp...");
    context.wait_for(GameSettings::instance().POST_WARP_DELAY0);

    if (location.post_arrival_maneuver == nullptr){
        return;
    }

    location.post_arrival_maneuver(stream, context);
    context.wait_for_all_requests();
}




void goto_camp_from_overworld(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context
){
    auto start = current_time();
    std::chrono::seconds grace_period(0);
    while (true){
        {
            EscapeFromAttack session(
                env, stream, context,
                grace_period, std::chrono::seconds(10)
            );
            session.run_session();
        }

        if (current_time() - start > std::chrono::seconds(60)){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "Unable to escape from being attacked.",
                stream
            );
        }

        //  Open the map.
        pbf_press_button(context, BUTTON_MINUS, 160ms, 240ms);
        {
            MapDetector detector;
            int ret = wait_until(
                stream, context,
                std::chrono::seconds(5),
                {{detector}}
            );
            if (ret < 0){
//                dump_image(stream.logger(), env.program_info(), "MapNotDetected", stream.video().snapshot());
                stream.log_warning("Map not detected after 5 seconds.");
                pbf_mash_button(context, BUTTON_B, 1000ms);
                context.wait_for_all_requests();
                continue;
            }
            stream.log_info("Found map!");
            context.wait_for(std::chrono::milliseconds(500));
        }

        //  Try to fly back to camp.
        pbf_press_button(context, BUTTON_X, 160ms, 240ms);

        {
            ButtonDetector detector(
                stream.logger(), stream.overlay(),
                ButtonType::ButtonA,
                {0.55, 0.40, 0.20, 0.40},
                std::chrono::milliseconds(200), true
            );
            int ret = wait_until(
                stream, context,
                std::chrono::seconds(2),
                {{detector}}
            );
            if (ret >= 0){
                stream.log_info("Flying back to camp...");
                pbf_mash_button(context, BUTTON_A, 1000ms);
                break;
            }
            stream.log_warning("Unable to fly. Are you under attack?");
        }

        pbf_mash_button(context, BUTTON_B, 1000ms);
        grace_period = std::chrono::seconds(5);
    }

    BlackScreenOverWatcher black_screen(COLOR_RED, {0.1, 0.1, 0.8, 0.6});
    int ret = wait_until(
        stream, context,
        std::chrono::seconds(20),
        {{black_screen}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to fly to camp after 20 seconds.",
            stream
        );
    }
    stream.log_info("Arrived at camp...");
    context.wait_for(GameSettings::instance().POST_WARP_DELAY0);
}

void fast_travel_from_overworld(
    ProgramEnvironment& env, VideoStream& stream, ProControllerContext& context,
    const TravelLocation& location
){

    auto start = current_time();
    std::chrono::seconds grace_period(0);
    while (true){
        {
            EscapeFromAttack session(
                env, stream, context,
                grace_period, std::chrono::seconds(10)
            );
            session.run_session();
        }

        if (current_time() - start > std::chrono::seconds(60)){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "Unable to escape from being attacked.",
                stream
            );
        }

        //  Open the map.
        pbf_press_button(context, BUTTON_MINUS, 160ms, 240ms);
        {
            MapDetector detector;
            int ret = wait_until(
                stream, context,
                std::chrono::seconds(5),
                {{detector}}
            );
            if (ret < 0){
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::SEND_ERROR_REPORT,
                    "Map not detected after 5 seconds.",
                    stream
                );
            }
            stream.log_info("Found map!");
            context.wait_for(std::chrono::milliseconds(500));
        }

        //  Warp to sub-camp.
        pbf_press_button(context, BUTTON_X, 160ms, 240ms);
        {
            ButtonDetector detector(
                stream.logger(), stream.overlay(),
                ButtonType::ButtonA,
                {0.55, 0.40, 0.20, 0.40},
                std::chrono::milliseconds(200), true
            );
            int ret = wait_until(
                stream, context,
                std::chrono::seconds(2),
                {{detector}}
            );
            if (ret >= 0){
                stream.log_info("Fast traveling...");
                pbf_wait(context, 400ms);
                if (location.warp_slot != 0){
                    for (size_t c = 0; c < location.warp_slot; c++){
                        pbf_press_dpad(context, DPAD_DOWN, 160ms, 240ms);
                    }
                }
                for (size_t c = 0; c < location.warp_sub_slot; c++){
                    const DpadPosition dir = (location.reverse_sub_menu_direction ? DPAD_UP : DPAD_DOWN);
                    pbf_press_dpad(context, dir, 160ms, 240ms);
                }
                pbf_mash_button(context, BUTTON_A, 1000ms);
                break;
            }
        }

        pbf_mash_button(context, BUTTON_B, 1000ms);
        grace_period = std::chrono::seconds(5);
    }
    BlackScreenOverWatcher black_screen(COLOR_RED, {0.1, 0.1, 0.8, 0.6});
    int ret = wait_until(
        stream, context,
        std::chrono::seconds(20),
        {{black_screen}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "Failed to fly to camp after 20 seconds.",
            stream
        );
    }
    stream.log_info("Arrived at camp...");
    context.wait_for(GameSettings::instance().POST_WARP_DELAY0);
    context.wait_for_all_requests();
}


void goto_Mai_from_camp(
    Logger& logger, ProControllerContext& context, Camp camp
){
    switch (camp){
    case Camp::FIELDLANDS_FIELDLANDS:
        //  80 - 128, time - 400
        pbf_move_left_joystick(context, {-0.336, -1}, 2400ms, 0ms);
        return;
    case Camp::MIRELANDS_MIRELANDS:
        pbf_move_left_joystick(context, {-1, +0.062}, 2480ms, 0ms);
        return;
    case Camp::COASTLANDS_BEACHSIDE:
        //  255, 150 -170, 600 too long
        pbf_move_left_joystick(context, {+1, -0.291}, 4400ms, 0ms);
        return;
    case Camp::HIGHLANDS_HIGHLANDS:
        //  255, 150 - 170
        pbf_move_left_joystick(context, {+1, -0.291}, 2960ms, 0ms);
        return;
    case Camp::ICELANDS_SNOWFIELDS:
        pbf_move_left_joystick(context, {+1, +0.031}, 2000ms, 0ms);
        return;
    default:
        throw InternalProgramError(
            &logger, PA_CURRENT_FUNCTION,
            "Unknown Camp when going to Mai: " + std::to_string((int)camp)
        );
    }
}

void goto_professor(Logger& logger, ProControllerContext& context, const TravelLocation& location){
    Camp camp = map_region_default_camp(location.region);
    goto_professor(logger, context, camp);
}


















}
}
}
