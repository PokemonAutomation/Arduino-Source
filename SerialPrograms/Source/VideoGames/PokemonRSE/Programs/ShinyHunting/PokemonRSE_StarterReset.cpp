/*  RS Starter Reset
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/StartupChecks/StartProgramChecks.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonRSE/Inference/Dialogs/PokemonRSE_BattleDialogs.h"
#include "VideoGames/PokemonRSE/Inference/Dialogs/PokemonRSE_DialogDetector.h"
#include "VideoGames/PokemonRSE/Inference/PokemonRSE_ShinyNumberDetector.h"
#include "VideoGames/PokemonRSE/PokemonRSE_Navigation.h"
#include "PokemonRSE_StarterReset.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonRSE{

StarterReset_Descriptor::StarterReset_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonRSE:StarterReset",
        Pokemon::STRING_POKEMON + " RSE", "[RS]Starter Reset - Video",
        "Programs/PokemonRSE/StarterReset.html",
        "Soft reset for a shiny starter. Ruby and Sapphire only.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct StarterReset_Descriptor::Stats : public StatsTracker{
    Stats()
        : resets(m_stats["Resets"])
        , shinystarter(m_stats["Shiny Starter"])
        , errors(m_stats["Errors"])
    {
        m_display_order.emplace_back("Resets");
        m_display_order.emplace_back("Shiny Starter");
        m_display_order.emplace_back("Errors", HIDDEN_IF_ZERO);
    }
    std::atomic<uint64_t>& resets;
    std::atomic<uint64_t>& shinystarter;
    std::atomic<uint64_t>& errors;
};
std::unique_ptr<StatsTracker> StarterReset_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}

StarterReset::StarterReset()
    : TARGET(
        "<b>Starter:</b><br>",
        {
            {Target::treecko, "treecko", "Treecko"},
            {Target::torchic, "torchic", "Torchic"},
            {Target::mudkip, "mudkip", "Mudkip"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        Target::treecko
    )
//    , STARTER_WAIT0(
//        "<b>Send out starter wait:</b><br>After pressing A to send out your selected starter, wait this long for the animation. Make sure to add extra time in case it is shiny.",
//        LockMode::LOCK_WHILE_RUNNING,
//        "6000 ms"
//    )
    , NOTIFICATION_SHINY_STARTER(
        "Shiny Starter",
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
    , NOTIFICATION_STATUS_UPDATE("Status Update", true, false, std::chrono::seconds(3600))
    , NOTIFICATIONS({
        &NOTIFICATION_SHINY_STARTER,
        &NOTIFICATION_STATUS_UPDATE,
        &NOTIFICATION_PROGRAM_FINISH,
    })
{
    PA_ADD_OPTION(TARGET);
    PA_ADD_OPTION(NOTIFICATIONS);
}

void StarterReset::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StartProgramChecks::check_performance_class_wired_or_wireless(context);

    StarterReset_Descriptor::Stats& stats = env.current_stats<StarterReset_Descriptor::Stats>();

    /*
    * Settings: Text Speed fast.
    * Full screen, no filter? The device I'm using to test has similar looking output, but I don't have switch online+.
    * If on a retro handheld, make sure the screen matches that of NSO+.
    * 
    * Setup: Stand in front of the Professor's bag and save the game.
    * 
    * Required to fight, so have to do the SR method instead of run away
    * Soft reset programs are only for Ruby/Sapphire, as Emerald has the 0 seed issue.
    * 
    * This also assumes no dry battery.
    * 
    * WARNING: Timings in Emerald for the battle menu are slightly different. This won't work with Emerald at all.
    */

    bool shiny_starter = false;
    while (!shiny_starter){
        env.log_info("Opening bag and selecting starter.");
        pbf_press_button(context, BUTTON_A, 320ms, 1440ms);

        switch (TARGET){
        case Target::treecko:
            pbf_press_dpad(context, DPAD_LEFT, 320ms, 800ms);
            break;
        case Target::torchic:
            //Default cursor position, do nothing.
            break;
        case Target::mudkip:
            pbf_press_dpad(context, DPAD_RIGHT, 320ms, 800ms);
            break;
        default:
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "StarterReset: Invalid target.",
                env.console
            );
            break;
        }
        pbf_mash_button(context, BUTTON_A, 4320ms);
        context.wait_for_all_requests();

        env.log_info("Starting battle.");

        //Now mash B until the battle menu appears
        BattleMenuWatcher battle_menu(COLOR_RED);
        int ret = run_until<ProControllerContext>(
            env.console, context,
            [](ProControllerContext& context){
                pbf_mash_button(context, BUTTON_B, 8000ms);
            },
            {battle_menu}
        );
        context.wait_for_all_requests();
        if (ret != 0){
            env.console.log_warning("Failed to detect battle menu.");
        }else{
            env.log_info("Battle menu detected.");
        }

        //Open the summary and check the color of the number
        pbf_press_dpad(context, DPAD_DOWN, 320ms, 640ms);
        pbf_press_button(context, BUTTON_A, 320ms, 640ms);

        BlackScreenOverWatcher detector(COLOR_RED);
        int ret2 = wait_until(
            env.console, context,
            std::chrono::milliseconds(3000),
            {{detector}}
        );
        if (ret2 == 0){
            env.log_info("Entered party menu.");
        }else{
            env.log_error("Timed out waiting to enter party menu.");
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "StarterReset: Timed out waiting to enter party menu.",
                env.console
            );
        }

        pbf_press_button(context, BUTTON_A, 160ms, 1440ms);
        pbf_press_dpad(context, DPAD_DOWN, 320ms, 640ms);
        pbf_press_button(context, BUTTON_A, 320ms, 640ms);

        //Check second party member - used for testing with hacked in shiny starter
        //pbf_press_dpad(context, DPAD_DOWN, 320ms, 640ms);

        pbf_wait(context, 1000ms);
        context.wait_for_all_requests();

        VideoSnapshot screen = env.console.video().snapshot();
        ShinyNumberDetector shiny_checker(COLOR_YELLOW);
        shiny_starter = shiny_checker.read(env.console.logger(), screen);

        if (shiny_starter){
            env.log_info("Shiny starter detected!");
            stats.shinystarter++;
            send_program_status_notification(env, NOTIFICATION_SHINY_STARTER, "Shiny starter found!", screen, true);
        }else{
            env.log_info("Starter is not shiny.");
            env.log_info("Soft resetting.");
            send_program_status_notification(
                env, NOTIFICATION_STATUS_UPDATE,
                "Soft resetting."
            );
            stats.errors += soft_reset(env.console, context);
            stats.resets++;
            env.update_stats();
            context.wait_for_all_requests();
        }
    }

    //if system set to nintendo switch, have go home when done option?

    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}

}
}
}

