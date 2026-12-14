/*  BDSP State Recovery
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_StateRecovery.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{
    using namespace Pokemon;


const uint8_t MAX_AUTO_HUMANOIDS = 100;

//  Where the player rolls within each tick.
const uint8_t PLAYER_SLOT = 0;



StateRecovery_Descriptor::StateRecovery_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StateRecovery",
        STRING_POKEMON + " BDSP", "State Recovery",
        "",
        "Recover the RNG state by watching the player blink in the overworld.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


StateRecovery::StateRecovery()
    : EYE_BOX(
        "Eye Box",
        LockMode::LOCK_WHILE_RUNNING,
        BoxOption::EnableMode::ALWAYS_ENABLED,
        false,
        {0.475, 0.440, 0.025, 0.045}
    )
    , DRAW_EYE_BOX(
        "<b>Draw the eye box when the program starts:</b><br>"
        "Once the player is standing still, wait for you to drag a box around the eye on "
        "the video and press the button below. Turn this off to use the box above as it is.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , USE_EYE_BOX("Eye Box Ready")
    , HUMANOIDS(
        "<b>Characters that blink:</b><br>"
        "How many people at this location roll for blinks, including the player and ones "
        "off screen. Zero finds the number from the blinks (up to "
        + std::to_string(MAX_AUTO_HUMANOIDS) + ").",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, MAX_AUTO_HUMANOIDS
    )
    , COLLECTION_DISPLAY(true)
    , GO_HOME_WHEN_DONE(false)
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

    std::function<ImageFloatBox()> draw_box;
    if (DRAW_EYE_BOX){
        draw_box = [&](){
            wait_for_drawn_box(
                env.logger(), env.console.overlay(), context,
                EYE_BOX, USE_EYE_BOX, std::chrono::minutes(10)
            );
            return (ImageFloatBox)EYE_BOX;
        };
    }
    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;
    std::string failure;
    if (!start_eye_watcher(env, context, EYE_BOX, draw_box, watchers, callbacks, failure)){
        throw UserSetupError(env.logger(),
            "Could not watch the player's eye: " + failure + ". Start the program standing "
            "still in the overworld."
        );
    }

    env.log(
        "Watching the player blink. The overlay box should be sitting on the player's eye."
    );

    BlinkRecoveryConfig config;
    config.slots = {PLAYER_SLOT};
    config.tick_seconds = GameSettings::instance().BLINK_TICK_SECONDS;
    config.press_delay_seconds = GameSettings::instance().press_delay_seconds();
    if (HUMANOIDS != 0){
        config.humanoids = HUMANOIDS;
    }else{
        config.humanoids = 1;
        config.max_humanoids = MAX_AUTO_HUMANOIDS;
    }

    BlinkRecovery recovery = recover_state_or_find_eyes_again(
        env, context, player_eye(EYE_BOX), watchers, callbacks, COLLECTION_DISPLAY, config
    );
    if (!recovery.success){
        throw UserSetupError(env.logger(),
            "Gave up: " + recovery.failure_reason + ". Check the overlay box is on the "
            "player's eye, and that the log shows blinks arriving every few seconds."
        );
    }

    uint8_t humanoids = recovery.clock.humanoids;
    env.log("--------");
    env.log("The blinks fit " + std::to_string(humanoids) + " character(s) rolling each tick.",
        COLOR_BLUE);

    number_from_tick_start(recovery, PLAYER_SLOT);
    log_rng_state(env.logger(), recovery);
    STATE_DISPLAY.set_state(recovery.state, recovery.clock.anchor_advance);

    GO_HOME_WHEN_DONE.run_end_of_program(context);
}




}
}
}
