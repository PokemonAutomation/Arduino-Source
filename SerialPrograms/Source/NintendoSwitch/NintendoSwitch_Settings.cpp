/*  Nintendo Switch Settings Panel
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/StaticGlobals.h"
#include "NintendoSwitch_Settings.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{

using namespace std::chrono_literals;


const Resolution DEFAULT_RESOLUTION(1920, 1080);



TimingOptions::TimingOptions()
    : GroupOption(
        "Controller Timing Options",
        LockMode::UNLOCK_WHILE_RUNNING,
        EnableMode::ALWAYS_ENABLED,
        true,
        false
    )
    , WIRED(
        "<b>Wired Controller Timing Variation:</b><br>"
        "Assume that wired microcontrollers have a timing variation of no greater than this. "
        "This is used to adjust button delays to ensure they go through correctly.",
        LockMode::LOCK_WHILE_RUNNING,
        0ms, 200ms, "0 ms"
    )
    , WIRELESS(
        "<b>Wireless Timing Variation:</b><br>"
        "Assume that wireless controllers have a timing variation of no greater than this. "
        "This is used to adjust button delays to ensure they go through correctly.",
        LockMode::LOCK_WHILE_RUNNING,
        0ms, 200ms, "10 ms"
    )
    , SYSBOTBASE(
        "<b>sys-botbase 2 Timing Variation:</b><br>"
        "Assume that sys-botbase 2 controllers have a timing variation of no greater than this. "
        "This is used to adjust button delays to ensure they go through correctly.<br>"
        "sys-botbase 3 does not use this option since it is as stable as a wired microcontroller "
        "and is therefore categorized accordingly.",
        LockMode::LOCK_WHILE_RUNNING,
        0ms, 200ms, "150 ms"
    )
{
    PA_ADD_OPTION(WIRED);
    PA_ADD_OPTION(WIRELESS);
    PA_ADD_OPTION(SYSBOTBASE);
}





ConsoleSettings& ConsoleSettings::instance(){
    static ConsoleSettings settings;
    return settings;
}
ConsoleSettings::ConsoleSettings()
    : BatchOption(LockMode::LOCK_WHILE_RUNNING)
    , CONTROLLER_SETTINGS_TEXT(
        "<b>OEM Controller Settings:</b><br><br>"
        "The OEM controllers (official Joycons and Pro Controller) support colors. "
        "These tables will let you customize those colors."
        "<br>"
        "The \"Name\" column is an arbitrary text field to help you identify which device it is. "
        "By default it uses the name of the serial port. But this can be misleading if the port has changed. "
        "<br>"
        "Do not change the MAC address as it is used to identify which device the row belongs to. "
        "Changing it will not actually change the MAC address of the device."
        "<br><br>"
        "Changes take effect after resetting the device."
    )
    , LEFT_JOYCON_SETTINGS(ControllerType::NintendoSwitch_WirelessLeftJoycon)
    , RIGHT_JOYCON_SETTINGS(ControllerType::NintendoSwitch_WirelessRightJoycon)
    , TRUST_USER_CONSOLE_SELECTION(
        "<b>Trust User Console Selection:</b><br>"
        "Trust that the user's selection for the console type (Switch 1 vs. Switch 2) is correct.<br>"
        "Do not cross-check it. Do not stop the program if it disagrees with the user selection.<br>"
        "Don't enable this option unless you are encountering issues.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , BLIND_START_GAME_MASH(
        "<b>Blind Start Game Mash:</b><br>Mash A for this long to start the game when video inference is unavailable.",
        LockMode::LOCK_WHILE_RUNNING,
        "2000 ms"
    )
    , CLOSE_GAME_DELAY(
        "<b>Close Game Delay:</b><br>Delay from closing a game to when it's actually closed.",
        LockMode::LOCK_WHILE_RUNNING,
        "2000 ms"
    )
    , SETTINGS_TO_HOME_DELAY0(
        "<b>Settings to Home Delay:</b><br>Delay from pressing home anywhere in the settings to return to the home menu.",
        LockMode::LOCK_WHILE_RUNNING,
        "960 ms"
    )
    , START_GAME_REQUIRES_INTERNET(
        "<b>Start Game Requires Internet:</b><br>"
        "Set this to true if starting the game requires checking the internet. "
        "Otherwise, programs that require soft-resetting may not work properly.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , START_GAME_INTERNET_CHECK_DELAY0(
        "<b>Start Game Internet Check Delay:</b><br>"
        "If starting the game requires checking the internet, wait this long for it.",
        LockMode::LOCK_WHILE_RUNNING,
        "3000 ms"
    )
    , TOLERATE_SYSTEM_UPDATE_MENU_FAST(
        "<b>Tolerate System Update Menu (fast):</b><br>"
        "Some programs can bypass the system update menu at little performance cost. Setting this to true enables this.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , TOLERATE_SYSTEM_UPDATE_MENU_SLOW(
        "<b>Tolerate System Update Menu (slow):</b><br>"
        "Some programs can bypass the system update menu, but will take a noticeable performance hit. "
        "Setting this to true enables this.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , ENABLE_SBB3_PINGS(
        "<b>Enable sys-botbase 3 Pings:</b><br>"
        "Use sys-botbase's ping command for latency measurement instead of \"getVersion\".",
        LockMode::UNLOCK_WHILE_RUNNING,
        true
    )
    , ENABLE_SBB3_LOGGING(
        "<b>Enable sys-botbase 3 Logging:</b><br>"
        "Tell sys-botbase 3 to log its activity to its own log.",
        LockMode::UNLOCK_WHILE_RUNNING,
        false
    )
    , DATE_MENU_OPEN_SWITCH2_0(
        "<b>Open Date Menu (Switch 2):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        "208 ms"
    )
    , DATE_MENU_CLOSE_SWITCH2_0(
        "<b>Close Date Menu (Switch 2):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        "264 ms"
    )
    , CODEBOARD_ENTRY_SWITCH1_WIRED(
        "Fast Code Entry Timings (Switch 1 Wired Controller)",
        false,
        ControllerPerformanceClass::SerialPABotBase_Wired
    )
    , CODEBOARD_ENTRY_SWITCH1_WIRELESS(
        "Fast Code Entry Timings (Switch 1 Wireless Controller)",
        false,
        ControllerPerformanceClass::SerialPABotBase_Wireless
    )
    , CODEBOARD_ENTRY_SWITCH2_WIRED(
        "Fast Code Entry Timings (Switch 2 Wired Controller)",
        true,
        ControllerPerformanceClass::SerialPABotBase_Wired
    )
    , CODEBOARD_ENTRY_SWITCH2_WIRELESS(
        "Fast Code Entry Timings (Switch 2 Wireless Controller)",
        true,
        ControllerPerformanceClass::SerialPABotBase_Wireless
    )
    , KEYBOARD_SECTION("<font size=4><b>Keyboard to Controller Mappings:</b></font>")
    , GAMEPAD_SECTION("<font size=4><b>Gamepad to Controller Mappings:</b></font>")
{
    PA_ADD_STATIC(CONTROLLER_SETTINGS_TEXT);
    PA_ADD_OPTION(PROCON_SETTINGS);
    PA_ADD_OPTION(LEFT_JOYCON_SETTINGS);
    PA_ADD_OPTION(RIGHT_JOYCON_SETTINGS);
    PA_ADD_OPTION(TRUST_USER_CONSOLE_SELECTION);
    PA_ADD_OPTION(BLIND_START_GAME_MASH);
    PA_ADD_OPTION(CLOSE_GAME_DELAY);
    PA_ADD_OPTION(SETTINGS_TO_HOME_DELAY0);
    PA_ADD_OPTION(START_GAME_REQUIRES_INTERNET);
    PA_ADD_OPTION(START_GAME_INTERNET_CHECK_DELAY0);
    PA_ADD_OPTION(TOLERATE_SYSTEM_UPDATE_MENU_FAST);
    PA_ADD_OPTION(TOLERATE_SYSTEM_UPDATE_MENU_SLOW);
    PA_ADD_OPTION(ENABLE_SBB3_PINGS);
    PA_ADD_OPTION(ENABLE_SBB3_LOGGING);
    PA_ADD_OPTION(TIMING_OPTIONS);
    PA_ADD_OPTION(DATE_MENU_OPEN_SWITCH2_0);
    PA_ADD_OPTION(DATE_MENU_CLOSE_SWITCH2_0);
    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_OPTION(CODEBOARD_ENTRY_SWITCH1_WIRED);
        PA_ADD_OPTION(CODEBOARD_ENTRY_SWITCH1_WIRELESS);
        PA_ADD_OPTION(CODEBOARD_ENTRY_SWITCH2_WIRED);
        PA_ADD_OPTION(CODEBOARD_ENTRY_SWITCH2_WIRELESS);
        PA_ADD_OPTION(KEYBOARD_CONTROLLER_TIMINGS);
    }
    PA_ADD_STATIC(KEYBOARD_SECTION);
    PA_ADD_OPTION(KEYBOARD_MAPPINGS);
    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_STATIC(GAMEPAD_SECTION);
        PA_ADD_OPTION(GAMEPAD_MAPPINGS);
    }

    PROCON_SETTINGS.add_listener(*this);
    LEFT_JOYCON_SETTINGS.add_listener(*this);
    RIGHT_JOYCON_SETTINGS.add_listener(*this);
    update_controller_settings_visibility();
}
void ConsoleSettings::update_controller_settings_visibility(){
    size_t procon_rows = PROCON_SETTINGS.current_rows();
    size_t left_joycon_rows = LEFT_JOYCON_SETTINGS.current_rows();
    size_t right_joycon_rows = RIGHT_JOYCON_SETTINGS.current_rows();

    PROCON_SETTINGS.set_visibility(
        procon_rows ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );
    LEFT_JOYCON_SETTINGS.set_visibility(
        left_joycon_rows ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );
    RIGHT_JOYCON_SETTINGS.set_visibility(
        right_joycon_rows ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN
    );

    CONTROLLER_SETTINGS_TEXT.set_visibility(
        (procon_rows || left_joycon_rows || right_joycon_rows)
            ? ConfigOptionState::ENABLED
            : ConfigOptionState::HIDDEN
    );
}
void ConsoleSettings::on_config_value_changed(void* object){
    if (
        object == &PROCON_SETTINGS
        || object == &LEFT_JOYCON_SETTINGS
        || object == &RIGHT_JOYCON_SETTINGS
    ){
        update_controller_settings_visibility();
    }
}
void ConsoleSettings::load_json(const JsonValue& json){
    if (m_loaded){
        return;
    }
    m_loaded = true;
    BatchOption::load_json(json);
}






}
}






