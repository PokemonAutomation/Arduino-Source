/*  TotK Bow Item Duper
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonTools/StartupChecks/StartProgramChecks.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "ZeldaTotK_BowItemDuper.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace ZeldaTotK{

// using namespace Pokemon;

BowItemDuper_Descriptor::BowItemDuper_Descriptor()
    : SingleSwitchProgramDescriptor(
        "ZeldaTotK:BowItemDuper",
        "Zelda: TotK", "Bow Item Duper",
        "Programs/ZeldaTotK/BowItemDuper.html",
        "Use the Bow Swap Glitch to farm any fusable items.",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::NONE,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct BowItemDuper_Descriptor::Stats : public StatsTracker{
    Stats()
        : dupe_attempts(m_stats["Dupe Attempts"])
    {
        m_display_order.emplace_back("Dupe Attempts");
    }
    std::atomic<uint64_t>& dupe_attempts;
};
std::unique_ptr<StatsTracker> BowItemDuper_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}

BowItemDuper::BowItemDuper()
    : ATTEMPTS(
        "<b>Duplication Attempts:</b><br>The number of times you wish to run this routine.",
        LockMode::UNLOCK_WHILE_RUNNING,
        100
    )
    , TICK_DELAY0(
        "<b>Menu Delay:</b><br>Adjustable delay for exiting and reentering the menu. "
        "This should not typically be lower than 5 nor exceed 25 for successful results. "
        "Too low and the game will eat inputs and put the program in an irrecoverable state. "
        "Too high and the dupes will not be successful.",
        LockMode::UNLOCK_WHILE_RUNNING,
        "120 ms"
    )
    , GO_HOME_WHEN_DONE(false)
    , NOTIFICATION_STATUS_UPDATE("Status Update", true, false, std::chrono::seconds(3600))
    , NOTIFICATIONS({
        &NOTIFICATION_STATUS_UPDATE,
        &NOTIFICATION_PROGRAM_FINISH,
        // &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_OPTION(ATTEMPTS);
    PA_ADD_OPTION(TICK_DELAY0);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
    PA_ADD_OPTION(NOTIFICATIONS);
}

void BowItemDuper::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StartProgramChecks::check_performance_class_wired_or_wireless(context);

    // assert_16_9_720p_min(env.logger(), env.console);

    //  just do a forever loop where we have to do stuff
    uint32_t c = 0;
    BowItemDuper_Descriptor::Stats& stats = env.current_stats<BowItemDuper_Descriptor::Stats>();

    while (c < ATTEMPTS){

        env.log("Current Attempts: " + tostr_u_commas(c));

        //  this routine is thanks to koboldtime#2248 on the PA discord server
        //  it has been adjusted and modified by denvoros#0001

        //  zr to pull out bow
        pbf_press_button(context, BUTTON_ZR, 96ms, 96ms);
        //  dpad up to try to fuse the item, release for a while to make sure fused
        pbf_press_dpad(context, DPAD_UP, 160ms, 1600ms);
        
        //  then go ahead and enter the menu and do the various menuing in order to actually perform glitch
        pbf_press_button(context, BUTTON_PLUS, 160ms, 80ms);

        //  drop current bow
        pbf_press_button(context, BUTTON_A, 80ms, 80ms);
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 40ms);
        pbf_press_button(context, BUTTON_A, 80ms, 80ms);
        //  now go to other bow and equip
        pbf_press_dpad(context, DPAD_RIGHT, 80ms, 40ms);
        pbf_press_button(context, BUTTON_A, 80ms, 80ms);
        pbf_press_button(context, BUTTON_A, 80ms, 120ms);

        //  NOW WE HAVE TO PRESS PLUS AS FAST AS POSSIBLE
        pbf_press_button(context, BUTTON_PLUS, 24ms, TICK_DELAY0);
        pbf_press_button(context, BUTTON_PLUS, 24ms, 24ms);

        //  navigate back to the "current" bow, then drop it
        pbf_press_dpad(context, DPAD_LEFT, 80ms, 40ms);
        pbf_press_button(context, BUTTON_A, 80ms, 80ms);
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 40ms);
        pbf_press_button(context, BUTTON_A, 80ms, 160ms);

        //  back to overworld
        pbf_press_button(context, BUTTON_PLUS, 80ms, 80ms);

        //  turn around
        pbf_move_left_joystick(context, {0, +1}, 24ms, 80ms);
        //  wait half a second
        pbf_wait(context, 300ms);

        //  pick up both bows
        pbf_press_button(context, BUTTON_A, 160ms, 80ms);
        pbf_press_button(context, BUTTON_A, 160ms, 160ms);

        //  turn back around and wait before reopening menu
        pbf_move_left_joystick(context, {0, -1}, 24ms, 80ms);
        //  wait half a second
        pbf_wait(context, 400ms);

        //  now go back into the menu
        pbf_press_button(context, BUTTON_PLUS, 80ms, 80ms);

        //  reset the cursor location, then go back to overworld to start again
        pbf_press_dpad(context, DPAD_LEFT, 80ms, 40ms);

        pbf_press_button(context, BUTTON_PLUS, 160ms, 320ms);
        //  NOTE: needs a short buffer between runs to make sure new bow is ready

        //  wait for everything before we try anything else
        context.wait_for_all_requests();

        //  increment counter, increment stats
        c++;
        stats.dupe_attempts++;
        env.update_stats();
        send_program_status_notification(env, NOTIFICATION_STATUS_UPDATE);

    }

    //  then we can finish up
    GO_HOME_WHEN_DONE.run_end_of_program(context);
    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}

}
}
}

