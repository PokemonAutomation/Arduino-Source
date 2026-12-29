/*  Game Entry
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Tools/ErrorDumper.h"
#include "CommonFramework/Tools/ProgramEnvironment.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "VideoGames/PokemonLZA/PokemonLZA_Settings.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_SelectionArrowDetector.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_DialogDetector.h"
#include "PokemonLZA_GameEntry.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLZA{

bool reset_game_to_gamemenu(
    ConsoleHandle& console, ProControllerContext& context
){
    from_home_close_and_reopen_game(console, context, true);

    //  Now the game has opened:
    return openedgame_to_gamemenu(console, context, GameSettings::instance().START_GAME_WAIT);
}

//  From the game menu screen (where "Press A" is displayed to enter the game),
//  mash A to enter the game and wait until the black screen is gone.
bool gamemenu_to_ingame(
    VideoStream& stream, ProControllerContext& context,
    Milliseconds enter_game_timeout
){
    stream.log_info("Mashing A to enter game...");
    while (true){
        BlackScreenWatcher black_screen(COLOR_RED, {0.1, 0.04, 0.8, 0.3});
        BlueDialogWatcher dialog(COLOR_YELLOW);
        SelectionArrowWatcher arrow(
            COLOR_BLUE,
            &stream.overlay(),
            SelectionArrowType::RIGHT,
            {0.2, 0.5, 0.6, 0.3}
        );
        context.wait_for_all_requests();
//        stream.log("Waiting to enter game...");
        int ret = run_until<ProControllerContext>(
            stream, context,
            [=](ProControllerContext& context){
                pbf_mash_button(context, BUTTON_A, 2s);
                pbf_wait(context, enter_game_timeout);
            },
            {
                black_screen,
                dialog,
                arrow,
            }
        );
        switch (ret){
        case 0:
            stream.log_debug("Detected black screen.", COLOR_BLUE);
            break;
        case 1:
            stream.log_debug("Detected dialog.", COLOR_BLUE);
            pbf_press_button(context, BUTTON_B, 160ms, 240ms);
            continue;
        case 2:
            stream.log_debug("Detected backup save arrow.", COLOR_BLUE);
            pbf_press_button(context, BUTTON_A, 160ms, 240ms);
            continue;
        default:
            stream.log_warning("Timed out waiting for black screen.");
            return false;
        }
        break;
    }

    stream.log_info("Black screen detected");

    {
        BlackScreenWatcher detector(
            COLOR_RED,
            {0.1, 0.04, 0.8, 0.3},
            100, 10,
            BlackScreenWatcher::FinderType::GONE
        );
        int ret = wait_until(
            stream, context,
            std::chrono::milliseconds(enter_game_timeout),
            {{detector}}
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
    ConsoleHandle& console, ProControllerContext& context,
    bool backup_save,
    Milliseconds enter_game_timeout,
    Milliseconds post_wait_time
){
    console.log_info("Resetting game from Home...");
    console.overlay().add_log("Resetting game...");
    bool ok = true;
    ok &= reset_game_to_gamemenu(console, context);

    if (backup_save){
        console.log_info("Loading backup save!");
        console.overlay().add_log("Use Backup Save");
        pbf_wait(context, 1000ms);
        ssf_press_dpad(context, DPAD_UP, 0ms, 200ms);
        ssf_press_button(context, BUTTON_B | BUTTON_X, 1000ms, 200ms);
    }

    ok &= gamemenu_to_ingame(
        console, context,
        enter_game_timeout
    );
    if (!ok){
        dump_image(console.logger(), env.program_info(), console.video(), "StartGame");
    }
    console.log_info("Entered game! Waiting out grace period.");
    pbf_wait(context, post_wait_time);
    context.wait_for_all_requests();
    return ok;
}
bool reset_game_from_home(
    ProgramEnvironment& env,
    ConsoleHandle& console, ProControllerContext& context,
    bool backup_save,
    Milliseconds post_wait_time
){
    return reset_game_from_home(
        env, console, context,
        backup_save,
        GameSettings::instance().ENTER_GAME_WAIT0,
        post_wait_time
    );
}


}
}
}
