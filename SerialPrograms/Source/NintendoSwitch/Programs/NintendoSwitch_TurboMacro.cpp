/*  Turbo Macro
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "NintendoSwitch_TurboMacro.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{


TurboMacro_Descriptor::TurboMacro_Descriptor()
    : SingleSwitchProgramDescriptor(
        "NintendoSwitch:TurboMacro",
        "Nintendo Switch", "Turbo Macro",
        "Programs/NintendoSwitch/TurboMacro.html",
        "Create macros",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::NONE,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

struct TurboMacro_Descriptor::Stats : public StatsTracker{
    Stats()
        : macro_loops(m_stats["Macro Loops"])
        , commands_sent(m_stats["Commands Sent"])
    {
        m_display_order.emplace_back("Macro Loops", HIDDEN_IF_ZERO);
        m_display_order.emplace_back("Commands Sent", HIDDEN_IF_ZERO);
    }

    std::atomic<uint64_t>& macro_loops;
    std::atomic<uint64_t>& commands_sent;
};
std::unique_ptr<StatsTracker> TurboMacro_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}

TurboMacro::TurboMacro()
    : LOOP(
        "<b>Number of times to loop:</b><br>(Set to zero to loop forever.)",
        LockMode::UNLOCK_WHILE_RUNNING,
        100, 0
    )
    , TABLE(
        "Command Schedule:",
        {
            ControllerClass::NintendoSwitch_ProController,
            ControllerClass::NintendoSwitch_LeftJoycon,
            ControllerClass::NintendoSwitch_RightJoycon,
        }
    )
    , NOTIFICATION_STATUS_UPDATE("Status Update", true, false, std::chrono::seconds(3600))
    , NOTIFICATIONS({
        &NOTIFICATION_STATUS_UPDATE,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_RECOVERABLE,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_OPTION(LOOP);
    PA_ADD_OPTION(TABLE);
    PA_ADD_OPTION(NOTIFICATIONS);
}


void TurboMacro::program(SingleSwitchProgramEnvironment& env, CancellableScope& scope){

    //  Connect the controller.
    //pbf_press_button(context, BUTTON_LCLICK, 40ms, 40ms);

    TurboMacro_Descriptor::Stats& stats = env.current_stats<TurboMacro_Descriptor::Stats>();
    for (uint32_t c = 0; c < LOOP || LOOP == 0; c++){
        send_program_status_notification(env, NOTIFICATION_STATUS_UPDATE);
        stats.commands_sent += TABLE.run(scope, env.console.controller());
        stats.macro_loops++;
        env.update_stats();
    }

    //  Commands are queued on the controller. Wait for all of them to finish
    //  before notifying that the program is done.
    env.console.controller().wait_for_all(&scope);

    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}


}
}
