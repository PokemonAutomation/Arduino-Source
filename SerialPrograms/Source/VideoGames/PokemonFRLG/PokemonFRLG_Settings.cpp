/*  Pokemon FRLG Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Pokemon/Pokemon_Strings.h"

#include "PokemonFRLG_Settings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace Pokemon;



GameSettings& GameSettings::instance(){
    static GameSettings settings;
    return settings;
}
GameSettings::~GameSettings(){
    DEVICE.remove_listener(*this);
    GAME_BOX.remove_listener(*this);
    GAME_BOX.X.remove_listener(*this);
    GAME_BOX.Y.remove_listener(*this);
    GAME_BOX.WIDTH.remove_listener(*this);
    GAME_BOX.HEIGHT.remove_listener(*this);
}
GameSettings::GameSettings()
    : BatchOption(LockMode::LOCK_WHILE_RUNNING)
    , m_game_device_settings("<font size=4><b>Game Device settings:</b></font>")
    , DEVICE(
        "<b>Device:</b><br>Select the device the game is running on. "
        "Refer to the documentation for specific setups.",
        {
            {Device::switch_1_2,            "switch_1_2",           "Nintendo Switch 1 and 2"},
            //{Device::dev_test,              "dev_test",             "dev test rg35xx"},
            //{Device::custom,                "custom",               "Custom"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        Device::switch_1_2
    )
    , GAME_BOX(
        "Game Box: The part of the screen containing the actual video feed.",
        LockMode::LOCK_WHILE_RUNNING,
        GroupOption::EnableMode::ALWAYS_ENABLED,
        true,
        {0.09375, 0.00462963, 0.8125, 0.962963}
    )
    , m_soft_reset_timings("<font size=4><b>Soft Reset Timings:</b></font>")
    , SELECT_BUTTON_MASH0(
        "<b>Start Button Mash:</b><br>Mash select for this long after a soft reset to get to Press Start.",
        LockMode::LOCK_WHILE_RUNNING,
        "5000 ms"
    )
    , ENTER_GAME_WAIT0(
        "<b>Enter Game Wait:</b><br>Wait this long for the game to load.",
        LockMode::LOCK_WHILE_RUNNING,
        "3000 ms"
    )
    , ENTER_GAME_MASH0(
        "<b>Enter Game Mash:</b><br>Mash B for this long after loading a save to bypass the \"Previously On Your Quest...\" screens.",
        LockMode::LOCK_WHILE_RUNNING,
        "3000 ms"
    )
    , m_rng_settings("<font size=4><b>RNG Settings:</b></font>")
    , HANDLE_ONLINE_LICENSE_CHECK(
        "<b>Handle Online License Check:</b><br>"
        "Turn this on if your console checks the game's license online when it starts the game: "
        "the game goes back to the Home menu for a few seconds before it starts. "
        "The RNG programs' hard reset then waits for the game to start instead of using a fixed delay.",
        LockMode::LOCK_WHILE_RUNNING,
        false //  default
    )
    , RUN_RNG_START_CHECKS(
        "<b>Run Start Checks:</b><br>"
        "Run pre-program validation checks, e.g. that your party has enough free slots.",
        LockMode::LOCK_WHILE_RUNNING,
        true //  default
    )
    , m_shiny_audio_settings("<font size=4><b>Shiny Audio Settings:</b></font>")
    , SHINY_SOUND_THRESHOLD(
        "<b>Shiny Sound Threshold:</b><br>Maximum error coefficient to trigger a shiny detection.",
        LockMode::LOCK_WHILE_RUNNING,
        0.80, 0, 1.0 //  0.87
    )
    , SHINY_SOUND_LOW_FREQUENCY(
        "<b>Shiny Sound Low Frequency (Hz):</b><br>High pass filter frequency for shiny sound.",
        LockMode::LOCK_WHILE_RUNNING,
        1000, 0, 48000 //  2000
    )
    , m_catch_audio_settings("<font size=4><b>Catch Audio Settings:</b></font>")
    , CATCH_FANFARE_THRESHOLD(
        "<b>Shiny Sound Threshold:</b><br>Maximum error coefficient to trigger catch detection.",
        LockMode::LOCK_WHILE_RUNNING,
        0.80, 0, 1.0
    )
{
    PA_ADD_STATIC(m_game_device_settings);
    PA_ADD_OPTION(DEVICE);
    PA_ADD_OPTION(GAME_BOX);
    PA_ADD_STATIC(m_soft_reset_timings);
    PA_ADD_OPTION(SELECT_BUTTON_MASH0);
    PA_ADD_OPTION(ENTER_GAME_WAIT0);
    PA_ADD_OPTION(ENTER_GAME_MASH0);
    PA_ADD_STATIC(m_rng_settings);
    PA_ADD_OPTION(HANDLE_ONLINE_LICENSE_CHECK);
    PA_ADD_OPTION(RUN_RNG_START_CHECKS);
    PA_ADD_STATIC(m_shiny_audio_settings);
    PA_ADD_OPTION(SHINY_SOUND_THRESHOLD);
    PA_ADD_OPTION(SHINY_SOUND_LOW_FREQUENCY);
    PA_ADD_OPTION(m_catch_audio_settings);
    PA_ADD_OPTION(CATCH_FANFARE_THRESHOLD);

    GameSettings::on_config_value_changed(this);
    DEVICE.add_listener(*this);
    GAME_BOX.add_listener(*this);
    GAME_BOX.X.add_listener(*this);
    GAME_BOX.Y.add_listener(*this);
    GAME_BOX.WIDTH.add_listener(*this);
    GAME_BOX.HEIGHT.add_listener(*this);
}

void GameSettings::on_config_value_changed(void* object){
    switch (DEVICE){
    case Device::switch_1_2:
        GAME_BOX.X.set(0.09375);
        GAME_BOX.Y.set(0.00462963);
        GAME_BOX.WIDTH.set(0.8125);
        GAME_BOX.HEIGHT.set(0.962963);
        GAME_BOX.set_visibility(ConfigOptionState::DISABLED);
        break;
    case Device::dev_test:
        GAME_BOX.X.set(0.125);
        GAME_BOX.Y.set(0.0564814814814815);
        GAME_BOX.WIDTH.set(0.7494791666666667);
        GAME_BOX.HEIGHT.set(0.8861111111111111);
        GAME_BOX.set_visibility(ConfigOptionState::DISABLED);
        break;
    case Device::custom:
        GAME_BOX.set_visibility(ConfigOptionState::ENABLED);
        break;
    default:
        GAME_BOX.X.set(0.09375);
        GAME_BOX.Y.set(0.00462963);
        GAME_BOX.WIDTH.set(0.8125);
        GAME_BOX.HEIGHT.set(0.962963);
        GAME_BOX.set_visibility(ConfigOptionState::ENABLED);
        break;
    }
}



GameSettings_Descriptor::GameSettings_Descriptor()
    : OptionsPanelDescriptor(
        "PokemonFRLG:GlobalSettings",
        STRING_POKEMON + " FRLG", "Game Settings",
        "Programs/PokemonFRLG/FRLGSettings.html",
        "Global " + STRING_POKEMON + " FireRed and LeafGreen Settings",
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






