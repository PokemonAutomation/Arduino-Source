/*  BDSP State Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Exceptions.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP_StateRecovery.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{
    using namespace Pokemon;


StateRecovery_Descriptor::StateRecovery_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StateRecovery",
        STRING_POKEMON + " BDSP", "State Recovery",
        "Programs/PokemonBDSP/StateRecovery.html",
        "Recover the RNG state by watching the player blink in the overworld.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


StateRecovery::StateRecovery()
    : DRAW_EYE_BOX(
        "Draw the eye box at the start:",
        "Drag a box around the player's eye on the video, then press the button below."
    )
    , USE_EYE_BOX("Eye Box Ready")
    , COLLECTION_DISPLAY(true)
    , GO_HOME_WHEN_DONE(false)
    , m_advancer(COLLECTION_DISPLAY, STATE_DISPLAY)
{
    PA_ADD_OPTION(EYE_BOX);
    PA_ADD_OPTION(DRAW_EYE_BOX);
    PA_ADD_OPTION(USE_EYE_BOX);
    PA_ADD_OPTION(HUMANOIDS);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
}


void StateRecovery::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    STATE_DISPLAY.reset();
    COLLECTION_DISPLAY.reset();
    m_advancer.reset_run();

    TargetAdvancerConfig config;
    config.humanoids = HUMANOIDS;
    config.max_auto_humanoids = 100;

    env.log("Watching the player blink. The overlay box should be sitting on the player's eye.");
    bool found;
    try{
        found = m_advancer.start_attempt(env, context, EYE_BOX, DRAW_EYE_BOX, USE_EYE_BOX, config);
    }catch (...){
        m_advancer.stop_watching();
        throw;
    }
    m_advancer.stop_watching();
    if (!found){
        throw UserSetupError(env.logger(),
            "Gave up: " + m_advancer.failure() + ". Start the program standing still in the overworld, "
            "check the overlay box is on the player's eye, and that the log shows blinks arriving "
            "every few seconds."
        );
    }

    GO_HOME_WHEN_DONE.run_end_of_program(context);
}


}
}
}
