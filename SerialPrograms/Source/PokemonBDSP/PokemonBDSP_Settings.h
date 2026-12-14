/*  Pokemon BDSP Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_Settings_H
#define PokemonAutomation_PokemonBDSP_Settings_H

#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/FloatingPointOption.h"
#include "Common/Cpp/Options/TimeDurationOption.h"
#include "CommonFramework/Panels/OptionsPanel.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class GameSettings : public BatchOption{
    GameSettings();
public:
    static GameSettings& instance();

    SectionDividerOption m_menu_navigation;
    MillisecondsOption OVERWORLD_TO_MENU_DELAY0;
    MillisecondsOption MENU_TO_OVERWORLD_DELAY0;
    MillisecondsOption GAME_TO_HOME_DELAY0;

    SectionDividerOption m_start_game_timings;
    MillisecondsOption START_GAME_WAIT0;
    MillisecondsOption ENTER_GAME_MASH0;
    MillisecondsOption ENTER_GAME_WAIT0;

    SectionDividerOption m_box_timings;
    MillisecondsOption BOX_SCROLL_DELAY0;
    MillisecondsOption BOX_CHANGE_DELAY0;
    MillisecondsOption BOX_PICKUP_DROP_DELAY0;
    MillisecondsOption MENU_TO_POKEMON_DELAY0;
    MillisecondsOption POKEMON_TO_BOX_DELAY1;
    MillisecondsOption BOX_TO_POKEMON_DELAY0;
    MillisecondsOption POKEMON_TO_MENU_DELAY0;

    SectionDividerOption m_advanced_options;
    FloatingPointOption SHINY_ALPHA_OVERALL_THRESHOLD;
    FloatingPointOption SHINY_ALPHA_SIDE_THRESHOLD;

    FloatingPointOption BALL_SPARKLE_ALPHA;
    FloatingPointOption STAR_SPARKLE_ALPHA;

    FloatingPointOption SHINY_DIALOG_ALPHA;

    FloatingPointOption SHINY_SOUND_THRESHOLD;
    FloatingPointOption SHINY_SOUND_LOW_FREQUENCY;
    FloatingPointOption SHINY_SOUND_ALPHA;

    SectionDividerOption m_rng;
    FloatingPointOption BLINK_TICK_SECONDS;
    MillisecondsOption PRESS_DELAY;

    //  Developer mode only: debug output for the blink-based RNG programs.
    SectionDividerOption m_rng_debug;
    BooleanCheckBoxOption SAVE_EYE_LOCATOR_CROPS;
    BooleanCheckBoxOption SAVE_BLINK_RECORDS;
    BooleanCheckBoxOption SAVE_BLINK_CROPS;

    double press_delay_seconds() const;

    bool save_eye_locator_crops() const;
    bool save_blink_records() const;
    bool save_blink_crops() const;
};




class GameSettings_Descriptor : public OptionsPanelDescriptor{
public:
    GameSettings_Descriptor();
};


class GameSettingsPanel : public OptionsPanelInstance{
public:
    using Descriptor = GameSettings_Descriptor;
    GameSettingsPanel();
private:
    GameSettings& settings;
};


}
}
}
#endif
