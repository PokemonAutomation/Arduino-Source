/*  Nintendo Switch Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_Settings_H
#define PokemonAutomation_NintendoSwitch_Settings_H

#include "Common/Cpp/ImageResolution.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/TimeDurationOption.h"
#include "Options/NintendoSwitch_CodeEntrySettingsOption.h"
#include "Controllers/Joycon/NintendoSwitch_JoyconSettings.h"
#include "Controllers/Procon/NintendoSwitch_ProControllerSettings.h"
#include "Controllers/NintendoSwitch_KeyboardMapping.h"
#include "Controllers/NintendoSwitch_GamepadMapping.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


extern const Resolution DEFAULT_RESOLUTION;


class TimingOptions : public GroupOption{
public:
    TimingOptions();

public:
    MillisecondsOption WIRED;
    MillisecondsOption WIRELESS;
    MillisecondsOption SYSBOTBASE;
};


class ConsoleSettings : public BatchOption, public ConfigOption::Listener{
    ConsoleSettings();
    virtual void load_json(const JsonValue& json) override;

    //  ConfigOption::Listener
    virtual void on_config_value_changed(void* object) override;
public:
    static ConsoleSettings& instance();

    StaticTextOption CONTROLLER_SETTINGS_TEXT;
    ProconSettingsTable PROCON_SETTINGS;
    JoyconSettingsTable LEFT_JOYCON_SETTINGS;
    JoyconSettingsTable RIGHT_JOYCON_SETTINGS;

    BooleanCheckBoxOption TRUST_USER_CONSOLE_SELECTION;
    MillisecondsOption BLIND_START_GAME_MASH;
    MillisecondsOption CLOSE_GAME_DELAY;
    MillisecondsOption SETTINGS_TO_HOME_DELAY0;
    BooleanCheckBoxOption START_GAME_REQUIRES_INTERNET;
    MillisecondsOption START_GAME_INTERNET_CHECK_DELAY0;
    BooleanCheckBoxOption TOLERATE_SYSTEM_UPDATE_MENU_FAST;
    BooleanCheckBoxOption TOLERATE_SYSTEM_UPDATE_MENU_SLOW;

    BooleanCheckBoxOption ENABLE_SBB3_PINGS;
    BooleanCheckBoxOption ENABLE_SBB3_LOGGING;

    TimingOptions TIMING_OPTIONS;

    MillisecondsOption DATE_MENU_OPEN_SWITCH2_0;
    MillisecondsOption DATE_MENU_CLOSE_SWITCH2_0;

    CodeboardTimingsOption CODEBOARD_ENTRY_SWITCH1_WIRED;
    CodeboardTimingsOption CODEBOARD_ENTRY_SWITCH1_WIRELESS;
    CodeboardTimingsOption CODEBOARD_ENTRY_SWITCH2_WIRED;
    CodeboardTimingsOption CODEBOARD_ENTRY_SWITCH2_WIRELESS;
    KeyboardControllerTimingsOption KEYBOARD_CONTROLLER_TIMINGS;

    SectionDividerOption KEYBOARD_SECTION;
    KeyboardMappingOption KEYBOARD_MAPPINGS;

    SectionDividerOption GAMEPAD_SECTION;
    GamepadMappingOption GAMEPAD_MAPPINGS;

private:
    //  Hide each controller settings table when it has no rows. Also hide
    //  the explanation when all of them are empty.
    void update_controller_settings_visibility();

    bool m_loaded = false;
};








}
}
#endif
