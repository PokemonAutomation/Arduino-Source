/*  Hard Reset
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Inference/NintendoSwitch_CheckOnlineDetector.h"
#include "NintendoSwitch/Inference/NintendoSwitch_HomeMenuDetector.h"
#include "NintendoSwitch/Inference/NintendoSwitch_StartGameUserSelectDetector.h"
#include "NintendoSwitch/Inference/NintendoSwitch_UpdatePopupDetector.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Settings.h"
#include "PokemonFRLG_BlindNavigation.h"
#include "PokemonFRLG_HardReset.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

namespace{

//  Press A on the selected profile. Return true only if the startup black screen
//  was observed here. False means no observation: either license handling is
//  disabled (the fixed delay is used without checking video), or the wait timed
//  out. False does not by itself mean launch failed; the caller still checks
//  startup and the resulting screen after pressing HOME.
bool start_game_and_wait(
    ConsoleHandle& console, ProControllerContext& context,
    Milliseconds launch_delay
){
    if (!GameSettings::instance().HANDLE_ONLINE_LICENSE_CHECK){
        pbf_press_button(context, BUTTON_A, 50ms, launch_delay);
        return false;
    }
    pbf_press_button(context, BUTTON_A, 50ms, 0ms);
    context.wait_for_all_requests();
    BlackScreenWatcher black_screen(COLOR_BLUE, {0.1, 0.15, 0.8, 0.7});
    const int result = wait_until(
        console, context, std::chrono::seconds(30), { black_screen },
        /* default_video_period */ 1ms
    );
    if (result < 0){
        console.log_warning("Game did not start within 30 seconds of the online license check.");
    }
    return result == 0;
}

}

void rng_reset_and_return_home(
    ConsoleHandle& console, ProControllerContext& context,
    Milliseconds& launch_delay,
    uint8_t user_slot
){
    // close the game
    go_home(console, context);
    close_game_from_home(console, context);

    bool update_popup = false;
    WallClock deadline = current_time() + std::chrono::minutes(5);
    while (true){
        if (current_time() > deadline){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "rng_start_game_and_return_home(): Failed to start game and return to Home within 5 minutes.",
                console
            );
        }

        StartGameUserSelectWatcher user_select(console, COLOR_GREEN);
        HomeMenuWatcher home(console, false, COLOR_RED, std::chrono::milliseconds(2000));
        UpdateMenuWatcher update_menu(console, COLOR_PURPLE);
        CheckOnlineWatcher check_online(COLOR_CYAN);
        BlackScreenWatcher black_screen(COLOR_BLUE, {0.1, 0.15, 0.8, 0.7});

        // first, get to the user select screen
        context.wait_for_all_requests();
        int ret2 = wait_until(
            console, context,
            std::chrono::seconds(30),
            {
                user_select,
                home,
                update_menu,
                check_online,
                black_screen
            }
        );

        //  Wait for screen to stabilize.
        context.wait_for(std::chrono::milliseconds(100));

        // some of these states might not be relevant at this point (if they would only show up after pressing A on a profile)
        switch (ret2){
        case 0:
            console.log_debug("Detected user-select screen.");
            move_to_user(context, user_slot);
            break;
        case 1:
            console.log_debug("Detected Home screen.", COLOR_BLUE);
            pbf_press_button(context, BUTTON_A, 160ms, 840ms);            
            continue;
        case 2:
            console.log_debug("Detected update menu.", COLOR_BLUE);
            pbf_press_dpad(context, DPAD_UP, 40ms, 0ms);
            pbf_press_button(context, BUTTON_A, 160ms, 840ms);     
            continue;
        case 3:
            console.log_debug("Detected check online.", COLOR_BLUE);
            context.wait_for(std::chrono::seconds(1));
            pbf_press_button(context, BUTTON_A, 160ms, 840ms);
            continue;
        case 4: 
            console.log_info("Detected black screen (no user selection screen). Closing game...");
            go_home(console, context);
            close_game_from_home(console, context);
            break;
        default:
            console.log_warning("rng_start_game_and_return_home(): No recognizable state after 30 seconds.");
            pbf_press_button(context, BUTTON_HOME, 160ms, 840ms);
            continue;
        }

        context.wait_for_all_requests();

        // By this point, the user selection menu is open with the desired profile selected, and the game hasn't yet been started.
        // OR the Switch only has one user, so the game will open directly from the Home screen
        // Everything up to this point has not been time-sensitive.
        // Waiting for all requests and using inference should be avoided for any button presses that happen *while the game is open*, 
        // but we can make sure we've gotten back to the home screen and pause there

        if (update_popup){
            pbf_press_button(context, BUTTON_A, 160ms, 840ms);
            pbf_press_dpad(context, DPAD_UP, 40ms, 0ms);
        }
        // Preserve startup seen before HOME: the later watcher may only see HOME.
        bool black_screen_detected = start_game_and_wait(console, context, launch_delay);
        pbf_press_button(context, BUTTON_HOME, 200ms, 1800ms);

        while(current_time() < deadline){
            // make sure a black screen appeared as a result of the button presses
            // if a popup appears, flag that it happened even if it gets closed by the home button press
            int ret3 = wait_until(
                console, context,
                std::chrono::seconds(2 + (update_popup ? 1 : 0)),
                { black_screen, update_menu },
                /* default_video_period */ 1ms
            );
            switch (ret3){
            case 0:
                console.log_info("Black screen detected.");
                black_screen_detected = true;
                break;
            case 1:
                console.log_info("Update menu detected.", COLOR_BLUE);
                update_popup = true;
            }

            context.wait_for_all_requests();

            // make sure we're back at the home screen. Otherwise, handle any undesired states
            int ret4 = wait_until(
                console, context,
                std::chrono::seconds(10),
                { 
                    home, 
                    user_select,
                    update_menu
                }
            );

            switch (ret4){
            case 0:
                if (black_screen_detected){
                    console.log_info("Detected Home screen after black screen.");
                    return;
                }else{
                    console.log_warning("Detected Home screen, but no black screen. Trying again from the beginning...");
                    launch_delay += 50ms; // bump this up in case it was too short
                    break; // back to the outer loop
                }
                return;
            case 1:
                console.log_warning("Detected user-select screen. Trying again...");
                move_to_user(context, user_slot);
                black_screen_detected = start_game_and_wait(console, context, launch_delay);
                pbf_press_button(context, BUTTON_HOME, 200ms, 2800ms);
                continue;
            case 2:
                console.log_warning("Detected update menu. Trying again...");
                pbf_press_dpad(context, DPAD_UP, 40ms, 0ms);
                black_screen_detected = start_game_and_wait(console, context, launch_delay);
                pbf_press_button(context, BUTTON_HOME, 200ms, 2800ms);
                continue;
            default:
                console.log_warning("rng_start_game_and_return_home(): No recognizable state after 10 seconds.");
                pbf_press_button(context, BUTTON_HOME, 160ms, 840ms);
                break; // back to outer loop
            }

            break;
        }
    }
}


void reset_and_perform_blind_sequence(
    ConsoleHandle& console, 
    ProControllerContext& context, 
    const Language& language,
    PokemonFRLG_RngTarget target,
    const SeedButton& seed_button,
    const BlackoutButton& extra_button,
    const RngTimings& timings,
    Milliseconds& launch_delay,
    bool safari_zone,
    uint8_t profile
){
    rng_reset_and_return_home(console, context, launch_delay, profile); 
    ConsoleType console_type = console.state().console_type();

    // attempt to resume the game and perform the blind sequence
    // by this point, the license check should be over, so we don't need to worry about it when resuming the game
    uint8_t attempts = 0;
    while(true){
        if (attempts >= 5){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "reset_and_perform_blind_sequence(): Failed to reset the game 5 times in a row.",
                console
            );  
        }
        console.log_info("Starting blind button presses...");
        UpdateMenuWatcher update_detector(console);
        StartGameUserSelectWatcher user_selection_detector(console);
        // any other fail conditions should be added here
        context.wait_for_all_requests();
        int ret = run_until<ProControllerContext>(
            console, context,
            [language, target, seed_button, extra_button, timings, safari_zone, console_type](ProControllerContext& context){
                perform_blind_sequence(context, language, target, seed_button, extra_button, timings, safari_zone, console_type);
            },
            { update_detector, user_selection_detector },
            5000ms
        );

        switch (ret){
        case 0: 
            attempts++;
            console.log_warning("Detected update window.");
            pbf_press_dpad(context, DPAD_UP, 40ms, 0ms);
            pbf_press_button(context, BUTTON_A, 80ms, 4000ms);
            context.wait_for_all_requests();
            continue;
        case 1:
            attempts++;
            console.log_warning("Detected the user selection screen. Reattempting to start the game");
            pbf_press_button(context, BUTTON_A, 160ms, 1040ms);
            go_home(console, context);
            continue;
        default:
            return;
        }
    }
}

#if 0
void reset_and_detect_copyright_text(ConsoleHandle& console, ProControllerContext& context, uint8_t profile){
    go_home(console, context);
    close_game_from_home(console, context);
    rng_start_game_and_return_home(console, context, uint8_t(0), profile);
    pbf_wait(context, 200ms); // add an extra delay to try to ensure the game doesn't fail to launch
    go_home(console, context);

    uint8_t attempts = 0;
    while(true){
        if (attempts >= 5){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "Failed to resume the game 5 times in a row.",
                console
            );  
        }

        UpdateMenuWatcher update_detector(console);
        StartGameUserSelectWatcher user_selection_detector(console);
        BlackScreenWatcher blackscreen_detector(COLOR_RED);
        context.wait_for_all_requests();
        int ret = run_until<ProControllerContext>(
            console, context,
            [](ProControllerContext& context){
                pbf_press_button(context, BUTTON_A, 80ms, 9920ms);
            },
            { update_detector, user_selection_detector, blackscreen_detector }
        );

        BlackScreenOverWatcher copyright_detector(COLOR_RED);
        int ret2;
        switch (ret){
        case 0: 
            attempts++;
            console.log_warning("Detected update window.");
            pbf_press_dpad(context, DPAD_UP, 40ms, 0ms);
            pbf_press_button(context, BUTTON_A, 80ms, 4000ms);
            context.wait_for_all_requests();
            continue;
        case 1:
            attempts++;
            console.log_warning("Detected the user selection screen. Reattempting to start the game");
            pbf_press_button(context, BUTTON_A, 160ms, 1040ms);
            go_home(console, context);
            continue;
        case 2: 
            context.wait_for_all_requests();
            ret2 = wait_until(
                console, context, 10000ms,
                {copyright_detector },
                1ms // catch black screen as quickly as possible
            );
            if (ret2 < 0){
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::SEND_ERROR_REPORT,
                    "Black screen detected for more than 10 seconds after starting game.",
                    console
                );
            }
            return;
        default:
            console.log_info("No black screen or update popup detected. Pressing A again...");
            continue;
        }
    }

}
#endif

}
}
}
