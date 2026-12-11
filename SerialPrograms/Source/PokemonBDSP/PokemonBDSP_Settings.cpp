/*  Pokemon BDSP Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/StaticGlobals.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP_Settings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;



GameSettings& GameSettings::instance(){
    static GameSettings settings;
    return settings;
}
GameSettings::GameSettings()
    : BatchOption(LockMode::LOCK_WHILE_RUNNING)
    , m_menu_navigation("<font size=4><b>Menu Navigation Timings:</b></font>")
    , OVERWORLD_TO_MENU_DELAY0(
        "<b>Overworld to Menu Delay:</b><br>Delay to bring up the menu when pressing X in the overworld.",
        LockMode::LOCK_WHILE_RUNNING,
        "2000 ms"
    )
    , MENU_TO_OVERWORLD_DELAY0(
        "<b>Menu to Overworld Delay:</b><br>Delay to go from menu back to overworld.",
        LockMode::LOCK_WHILE_RUNNING,
        "2000 ms"
    )
    , GAME_TO_HOME_DELAY0(
        "<b>Game to Home Delay:</b><br>Delay from pressing home to entering the the Switch home menu.",
        LockMode::LOCK_WHILE_RUNNING,
        "1000 ms"
    )
    , m_start_game_timings("<font size=4><b>Start Game Timings:</b></font>")
    , START_GAME_WAIT0(
        "<b>Start Game Wait:</b><br>Wait this long for the game to load.",
        LockMode::LOCK_WHILE_RUNNING,
        "300 s"
    )
    , ENTER_GAME_MASH0(
        "<b>Enter Game Mash:</b><br>Mash A for this long to enter the game.",
        LockMode::LOCK_WHILE_RUNNING,
        "5000 ms"
    )
    , ENTER_GAME_WAIT0(
        "<b>Enter Game Wait:</b><br>Wait this long for the game to enter the overworld.",
        LockMode::LOCK_WHILE_RUNNING,
        "300 s"
    )
    , m_box_timings("<font size=4><b>Box Timings:</b></font> (for egg programs)")
    , BOX_SCROLL_DELAY0(
        "<b>Box Scroll Delay:</b><br>Delay to move the cursor.",
        LockMode::LOCK_WHILE_RUNNING,
        "240 ms"
    )
    , BOX_CHANGE_DELAY0(
        "<b>Box Change Delay:</b><br>Delay to change boxes.",
        LockMode::LOCK_WHILE_RUNNING,
        "1600 ms"
    )
    , BOX_PICKUP_DROP_DELAY0(
        "<b>Box Pickup/Drop Delay:</b><br>Delay to pickup/drop " + STRING_POKEMON + ".",
        LockMode::LOCK_WHILE_RUNNING,
        "400 ms"
    )
    , MENU_TO_POKEMON_DELAY0(
        "<b>Menu To " + STRING_POKEMON + " Delay:</b><br>Delay to enter " + STRING_POKEMON + " menu.",
        LockMode::LOCK_WHILE_RUNNING,
        "2400 ms"
    )
    , POKEMON_TO_BOX_DELAY1(
        "<b>" + STRING_POKEMON + " to Box Delay:</b><br>Delay to enter box system.",
        LockMode::LOCK_WHILE_RUNNING,
        "2560 ms"
    )
    , BOX_TO_POKEMON_DELAY0(
        "<b>Box to " + STRING_POKEMON + " Delay:</b><br>Delay to exit box system.",
        LockMode::LOCK_WHILE_RUNNING,
        "2000 ms"
    )
    , POKEMON_TO_MENU_DELAY0(
        "<b>" + STRING_POKEMON + " to Menu Delay:</b><br>Delay to return to menu.",
        LockMode::LOCK_WHILE_RUNNING,
        "2000 ms"
    )
    , m_advanced_options(
        "<font size=4><b>Advanced Options:</b> You should not need to touch anything below here.</font>"
    )
    , SHINY_ALPHA_OVERALL_THRESHOLD(
        "<b>Shiny Threshold (overall):</b><br>Threshold to detect a shiny encounter.",
        LockMode::LOCK_WHILE_RUNNING,
        4.0, 0
    )
    , SHINY_ALPHA_SIDE_THRESHOLD(
        "<b>Shiny Threshold (left/right):</b><br>Threshold to detect a left/right shiny.",
        LockMode::LOCK_WHILE_RUNNING,
        3.0, 0
    )
    , BALL_SPARKLE_ALPHA(
        "<b>Ball Sparkle Alpha:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1.0, 0
    )
    , STAR_SPARKLE_ALPHA(
        "<b>Star Sparkle Alpha:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1.0, 0
    )
    , SHINY_DIALOG_ALPHA(
        "<b>Shiny Dialog Alpha:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        3.5, 0
    )
    , SHINY_SOUND_THRESHOLD(
        "<b>Shiny Sound Threshold:</b><br>Maximum error coefficient to trigger a shiny detection.",
        LockMode::LOCK_WHILE_RUNNING,
        0.87, 0, 1.0
    )
    , SHINY_SOUND_LOW_FREQUENCY(
        "<b>Shiny Sound Low Frequency (Hz):</b><br>High pass filter frequency for shiny sound.",
        LockMode::LOCK_WHILE_RUNNING,
        5000, 0, 48000
    )
    , SHINY_SOUND_ALPHA(
        "<b>Shiny Sound Alpha:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        5.0, 0
    )
    , m_rng("<font size=4><b>RNG:</b></font>")
    , BLINK_TICK_SECONDS(
        "<b>Blink tick length (seconds):</b><br>"
        "How often each character on screen rolls for a blink, used to time RNG presses. "
        "Change this only if attempts keep missing in the same direction: a little higher "
        "if they land early, a little lower if they land late.",
        LockMode::LOCK_WHILE_RUNNING,
        BDSP_HUMANOID_TICK_SECONDS, 1.000, 1.040
    )
    , PRESS_DELAY(
        "<b>Press delay:</b><br>"
        "How long after the middle of a blink tick RNG presses are made. The game's ticks "
        "fall a little before the blinks show on screen, by an amount that depends on the "
        "capture setup. Change this only if attempts keep landing one tick early (raise it) "
        "or one tick late (lower it).",
        LockMode::LOCK_WHILE_RUNNING,
        std::chrono::milliseconds(0), std::chrono::milliseconds(1000),
        std::to_string((int)(BDSP_PRESS_DELAY_SECONDS * 1000)) + " ms"
    )
    , m_rng_debug(
        "<font size=4><b>RNG Debugging:</b></font> (developer mode) Files go to the "
        "user files folder and can be read with the scripts in SerialPrograms/Scripts/PokemonBDSP."
    )
    , SAVE_EYE_LOCATOR_CROPS(
        "<b>Save eye locator crops:</b><br>While an eye is being located from its blinks, "
        "save every search-box crop to <i>DebugDumps/EyeLocator/</i>. About 30 small PNGs a second per "
        "eye, for up to a minute.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , SAVE_BLINK_RECORDS(
        "<b>Save blink recovery records:</b><br>For every state recovery, save each eye's "
        "match scores, the blinks read from them, and the solved or provisional state to "
        "<i>DebugDumps/BlinkRecovery/</i>. Small.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , SAVE_BLINK_CROPS(
        "<b>Save blink watcher crops:</b><br>Also save every frame each blink watcher "
        "measures, into the recovery record. About 60 small PNGs a second per eye: several "
        "hundred MB over a long attempt.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
//    , m_experimental("<font size=4><b>Experimental/Beta Features:</b></font>")
{
    PA_ADD_STATIC(m_menu_navigation);
    PA_ADD_OPTION(OVERWORLD_TO_MENU_DELAY0);
    PA_ADD_OPTION(MENU_TO_OVERWORLD_DELAY0);
    PA_ADD_OPTION(GAME_TO_HOME_DELAY0);

    PA_ADD_STATIC(m_start_game_timings);
    PA_ADD_OPTION(START_GAME_WAIT0);
    PA_ADD_OPTION(ENTER_GAME_MASH0);
    PA_ADD_OPTION(ENTER_GAME_WAIT0);

    PA_ADD_STATIC(m_box_timings);
    PA_ADD_OPTION(BOX_SCROLL_DELAY0);
    PA_ADD_OPTION(BOX_CHANGE_DELAY0);
    PA_ADD_OPTION(BOX_PICKUP_DROP_DELAY0);
    PA_ADD_OPTION(MENU_TO_POKEMON_DELAY0);
    PA_ADD_OPTION(POKEMON_TO_BOX_DELAY1);
    PA_ADD_OPTION(BOX_TO_POKEMON_DELAY0);
    PA_ADD_OPTION(POKEMON_TO_MENU_DELAY0);

    PA_ADD_STATIC(m_advanced_options);
    PA_ADD_OPTION(SHINY_ALPHA_OVERALL_THRESHOLD);
    PA_ADD_OPTION(SHINY_ALPHA_SIDE_THRESHOLD);
    PA_ADD_OPTION(BALL_SPARKLE_ALPHA);
    PA_ADD_OPTION(STAR_SPARKLE_ALPHA);
    PA_ADD_OPTION(SHINY_DIALOG_ALPHA);
    PA_ADD_OPTION(SHINY_SOUND_THRESHOLD);
    PA_ADD_OPTION(SHINY_SOUND_LOW_FREQUENCY);
    PA_ADD_OPTION(SHINY_SOUND_ALPHA);

    PA_ADD_STATIC(m_rng);
    PA_ADD_OPTION(BLINK_TICK_SECONDS);
    PA_ADD_OPTION(PRESS_DELAY);

    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_STATIC(m_rng_debug);
        PA_ADD_OPTION(SAVE_EYE_LOCATOR_CROPS);
        PA_ADD_OPTION(SAVE_BLINK_RECORDS);
        PA_ADD_OPTION(SAVE_BLINK_CROPS);
    }

//    PA_ADD_STATIC(m_experimental);
}





double GameSettings::press_delay_seconds() const{
    return std::chrono::duration_cast<std::chrono::duration<double>>(PRESS_DELAY.get()).count();
}

bool GameSettings::save_eye_locator_crops() const{
    return STATIC_GLOBALS.DEVELOPER_MODE && SAVE_EYE_LOCATOR_CROPS;
}
bool GameSettings::save_blink_records() const{
    return STATIC_GLOBALS.DEVELOPER_MODE && SAVE_BLINK_RECORDS;
}
bool GameSettings::save_blink_crops() const{
    return STATIC_GLOBALS.DEVELOPER_MODE && SAVE_BLINK_CROPS;
}



GameSettings_Descriptor::GameSettings_Descriptor()
    : OptionsPanelDescriptor(
        "PokemonBDSP:GlobalSettings",
        STRING_POKEMON + " BDSP", "Game Settings",
        "Programs/PokemonBDSP/PokemonSettings.html",
        "Global " + STRING_POKEMON + " Brilliant Diamond and Shing Pearl Settings",
        PanelQualityStanding::OFFICIAL
    )
{}



GameSettingsPanel::GameSettingsPanel()
    : settings(GameSettings::instance())
{
    PA_ADD_OPTION(settings);
}





}
}
}






