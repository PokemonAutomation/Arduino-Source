/*  Game Entry
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

//#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/Tools/ErrorDumper.h"
#include "CommonFramework/Tools/ProgramEnvironment.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
//#include "Controllers/ControllerTypes.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "VideoGames/PokemonLGPE/PokemonLGPE_Settings.h"
#include "PokemonLGPE_GameEntry.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLGPE{


bool reset_game_to_gamemenu(
    ConsoleHandle& console, JoyconContext& context
){
    close_game_from_home(console, context);
    start_game_from_home(
        console,
        context,
        0, 0
    );

    //  Now the game has opened:
    return openedgame_to_gamemenu(console, context, GameSettings::instance().START_GAME_WAIT1);
}

bool gamemenu_to_ingame(
    VideoStream& stream, JoyconContext& context,
    Milliseconds mash_duration, Milliseconds enter_game_timeout
){
    //  Includes choosing the controller.
    //  Controllers are disconnected? on selection screen so make sure to mash.
    stream.log_info("Mashing A to enter game and select controller...");

    //  Slow mash to minimize chance of silent disconnect while the controller
    //  disconnects and reconnects.
    {
        BlackScreenOverWatcher detector(COLOR_RED, {0.2, 0.2, 0.6, 0.6});
        stream.log_info("Connecting controller...");
        int ret = run_until<JoyconContext>(
            stream, context,
            [](JoyconContext& context){
                for (int c = 0; c < 20; c++){
                    pbf_press_button(context, BUTTON_A, 200ms, 800ms);
                }
            },
            {detector}
        );
        if (ret == 0){
            stream.log_info("Loading game...");
        }else{
            stream.log_warning("Timed out waiting to connect controller.");
            return false;
        }
    }
//    pbf_mash_button(context, BUTTON_A, mash_duration);

    context.wait_for_all_requests();

    //  White screen, Pikachu/Eevee running across the screen. Mash will not speed it up.
    //  Mash A at then end to enter continue screen
    {
        BlackScreenOverWatcher detector(COLOR_RED, {0.2, 0.2, 0.6, 0.6});
        stream.log_info("Waiting to enter game...");
        int ret = run_until<JoyconContext>(
            stream, context,
            [&enter_game_timeout](JoyconContext& context){
                pbf_wait(context, enter_game_timeout);
                for (int c = 0; c < 20; c++){
                    pbf_press_button(context, BUTTON_A, 200ms, 800ms);
                }
            },
            {detector}
        );
        if (ret == 0){
            stream.log_info("At continue screen.");
        }else{
            stream.log_warning("Timed out waiting to enter game and select continue.");
            return false;
        }
    }
    pbf_wait(context, 1000ms);
    context.wait_for_all_requests();

    //  Continue your adventure.
    {
        BlackScreenOverWatcher detector(COLOR_YELLOW, {0.2, 0.2, 0.6, 0.6});
        int ret = run_until<JoyconContext>(
            stream, context,
            [](JoyconContext& context){
                for (int c = 0; c < 20; c++){
                    pbf_press_button(context, BUTTON_A, 200ms, 800ms);
                }
            },
            {detector}
        );
        if (ret == 0){
            stream.log_info("Entered game!");
            return true;
        }else{
            stream.log_warning("Timed out waiting to enter game.");
            return false;
        }
    }
}

bool reset_game_from_home(
    ProgramEnvironment& env,
    ConsoleHandle& console, JoyconContext& context,
    Milliseconds post_wait_time
){
    if (dynamic_cast<RightJoycon*>(&context.controller()) == nullptr){
        console.log_error("Right Joycon required!");
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "reset_game_from_home(): Right Joycon required.",
            console
        );
    }
    bool ok = true;
    ok &= reset_game_to_gamemenu(console, context);
    ok &= gamemenu_to_ingame(
        console, context,
        GameSettings::instance().ENTER_GAME_MASH0,
        GameSettings::instance().ENTER_GAME_WAIT0
    );
    if (!ok){
        dump_image(console.logger(), env.program_info(), console.video(), "StartGame");
    }
    console.log_info("Entered game! Waiting out grace period.");
    pbf_wait(context, post_wait_time);
    context.wait_for_all_requests();
    return ok;
}


void reset_game_from_game(
    ProgramEnvironment& env,
    ConsoleHandle& console, JoyconContext& context,
    std::atomic<uint64_t>* errors,
    Milliseconds post_wait_time
){
    while (true){
        pbf_press_button(context, BUTTON_HOME, 200ms, 2000ms);
        if (reset_game_from_home(env, console, context, 3000ms)){
            break;
        }
        env.log_warning("Resetting...");
        if (errors){
            (*errors)++;
            env.update_stats();
        }
    }

}



}
}
}
