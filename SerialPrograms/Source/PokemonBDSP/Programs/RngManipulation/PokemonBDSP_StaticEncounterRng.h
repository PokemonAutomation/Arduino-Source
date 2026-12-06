/*  BDSP Static Encounter RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Re-find the RNG position from the player's blinks after known seeds (found
 *  with the Blink Seed Finder), pick the nearest advance that produces a wanted static encounter, hold until that
 *  advance comes around, then turn to face the encounter and press A.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StaticEncounterRng_H
#define PokemonAutomation_PokemonBDSP_StaticEncounterRng_H

#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/BoxFloatOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/FloatingPointOption.h"
#include "Common/Cpp/Options/GroupOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include <memory>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "PokemonBDSP/Options/PokemonBDSP_PlayerModelOption.h"
#include "PokemonBDSP/Options/PokemonBDSP_ShortcutDirection.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class OverlayBoxScope;
namespace GameConsole{
    class ConsoleSystemSession;
}
namespace NintendoSwitch{
namespace PokemonBDSP{

class StaticRngOverlay;


class StaticEncounterRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    StaticEncounterRng_Descriptor();
};


//  IV calculator, as PokeFinder's: stats, nature and characteristic give each
//  IV's possible range; with seeds it also lists the advances that match.
//  A collapsed section of the panel, usable while a program runs.
class StaticIvCalculator : public GroupOption{
public:
    StaticIvCalculator();

    //  Settings (the Pokemon is always the Encounter preset's)
    IntegerEnumDropdownOption CHARACTERISTIC;
    IntegerEnumDropdownOption NATURE;
    SimpleIntegerOption<uint8_t> LEVEL;
    SimpleIntegerOption<uint16_t> HP;
    SimpleIntegerOption<uint16_t> ATTACK;
    SimpleIntegerOption<uint16_t> DEFENSE;
    SimpleIntegerOption<uint16_t> SPATK;
    SimpleIntegerOption<uint16_t> SPDEF;
    SimpleIntegerOption<uint16_t> SPEED;
    ButtonOption FIND;

    //  Information and results
    StaticTextOption INFORMATION;
    StaticTextOption IV_RESULT;

    //  Matching advances (seeds and range filled in from the panel and the last run)
    StringOption SEED0;
    StringOption SEED1;
    SimpleIntegerOption<uint64_t> SEARCH_FROM;
    SimpleIntegerOption<uint64_t> SEARCH_TO;
    //  The last run's target and final A, kept in the settings so they survive
    //  closing the program (filled in by each run; 0 = none).
    SimpleIntegerOption<uint64_t> LAST_TARGET;
    SimpleIntegerOption<uint64_t> LAST_AIM;
    StaticTextOption MATCHES;
};


class StaticEncounterRng : public SingleSwitchProgramInstance, public ConfigOption::Listener, public ButtonListener{
public:
    using Descriptor = StaticEncounterRng_Descriptor;
    StaticEncounterRng(GameConsole::ConsoleSystemSession& system);
    ~StaticEncounterRng();

    //  Keeps the Eye Box drawn on the video while the settings are open, so it
    //  can be lined up before pressing Start. Also refreshes the IV calculator.
    virtual void on_config_value_changed(void* object) override;
    //  The IV calculator's "Find IVs" button.
    virtual void on_press(ButtonCell& button) override;

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;
    void run_rng(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    //  Zoomed in on a dark cave the edges are black, which is not a border problem.
    virtual void start_program_border_check(VideoStream&, FeedbackType) override{}

public:
    enum class EyeSource{
        CAPTURE,
        BEDROOM,
    };
    enum class DexSwitch{
        NONE, L, R, ZL, ZR, PLUS, MINUS, Y, LEFT, RIGHT,
    };
    enum class AntiFidget{
        CAMERA,
        PLUS_LEFT,
        OFF,
    };
    enum class ShinyWanted{
        ANY,
        SHINY,
        SQUARE,
    };

private:
    ImageFloatBox eye_box() const;
    void update_eye_preview();
    //  Whether the Switch zoom is on, from its overlay on the video: the black
    //  bar of button hints (top or bottom) and the teal border.
    enum class ScreenZoom{
        UNKNOWN,
        UNZOOMED,
        ZOOMED,
    };
    ScreenZoom detect_zoom(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    //  Finds the player's eyes with the stock eye template (at the zoomed or
    //  unzoomed size), confirms with a blink, and moves the Eye Box onto one.
    //  Leaves the Eye Box as it is, and says so, if no eye is found.
    void find_eye_box(
        SingleSwitchProgramEnvironment& env, ProControllerContext& context, StaticRngOverlay& ui,
        ScreenZoom zoom
    );
    void update_iv_information();
    void find_ivs();
    void remember_seeds(uint64_t seed0, uint64_t seed1);
    void remember_aim(uint64_t target, uint64_t aim);

    GameConsole::ConsoleSystemSession& m_system;

    //  The last run's seeds and final A, for the IV calculator's advance search.
    Mutex m_last_lock;
    bool m_have_last_seeds = false;
    uint64_t m_last_seed0 = 0;
    uint64_t m_last_seed1 = 0;
    bool m_have_last_aim = false;
    uint64_t m_last_target = 0;
    uint64_t m_last_aim = 0;
    size_t m_iv_level_preset = (size_t)-1;   //  the preset the calculator's level was filled from
    Mutex m_preview_lock;
    std::unique_ptr<OverlayBoxScope> m_eye_preview;
    ImageFloatBox m_eye_preview_box;
    //  The advance / target / countdown lines on the video. Kept after a run
    //  finishes so the result stays on screen until the next run.
    std::unique_ptr<StaticRngOverlay> m_rng_overlay;

    SectionDividerOption m_section_watch;
    PlayerModelOption PLAYER_MODEL;
    SimpleIntegerOption<uint16_t> EYE_X;
    SimpleIntegerOption<uint16_t> EYE_Y;
    SimpleIntegerOption<uint16_t> EYE_WIDTH;
    SimpleIntegerOption<uint16_t> EYE_HEIGHT;
    EnumDropdownOption<EyeSource> EYE_SOURCE;
    BooleanCheckBoxOption AUTO_EYE;
    StringOption SEED0;
    StringOption SEED1;
    SimpleIntegerOption<uint64_t> SEARCH_MAX;
    BooleanCheckBoxOption POKEMON_BLINKS;

    SectionDividerOption m_section_pokemon;
    IntegerEnumDropdownOption ENCOUNTER_PRESET;
    SimpleIntegerOption<uint16_t> TID;
    SimpleIntegerOption<uint16_t> SID;
    SimpleIntegerOption<uint8_t> LEVEL;
    SimpleIntegerOption<uint8_t> GUARANTEED_IVS;
    IntegerEnumDropdownOption ABILITY_KIND;
    SimpleIntegerOption<uint8_t> GENDER_RATIO;
    BooleanCheckBoxOption SHINY_LOCKED;
    IntegerEnumDropdownOption SYNCHRONIZE;

    SectionDividerOption m_section_filter;
    EnumDropdownOption<ShinyWanted> SHINY_WANTED;
    SimpleIntegerOption<uint8_t> MIN_IV;
    IntegerEnumDropdownOption NATURE_WANTED;
    SimpleIntegerOption<uint16_t> MAX_WAIT_MINUTES;

    SectionDividerOption m_section_timing;
    SimpleIntegerOption<int64_t> ENCOUNTER_OFFSET;
    EnumDropdownOption<ShortcutDirection> TURN_DIRECTION;
    SimpleIntegerOption<uint16_t> PRESS_LATENCY_MS;
    FloatingPointOption MIN_PRESS_WINDOW;
    SimpleIntegerOption<uint8_t> LEADIN_A_PRESSES;
    SimpleIntegerOption<uint16_t> CRY_WAIT_MS;
    BooleanCheckBoxOption UNZOOM_BEFORE_TURN;
    SimpleIntegerOption<uint8_t> DIALOGUE_A_PRESSES;
    SimpleIntegerOption<uint16_t> DIALOGUE_GAP_MS;
    FloatingPointOption HOLD_UP_SECONDS;
    FloatingPointOption MASH_A_SECONDS;
    SimpleIntegerOption<uint16_t> SEQUENCE_START;
    BooleanCheckBoxOption TIMELINE_MODE;
    SimpleIntegerOption<uint8_t> TIMED_A_PRESSES;
    BooleanCheckBoxOption DRY_RUN;
    BooleanCheckBoxOption SLEEP_WHEN_DONE;
    EnumDropdownOption<AntiFidget> ANTI_FIDGET;
    SimpleIntegerOption<uint16_t> FIDGET_EVERY_SECONDS;
    SimpleIntegerOption<uint16_t> FIDGET_GAP_MS;
    StaticTextOption DEX_ADVANCE_NOTE;
    EnumDropdownOption<DexSwitch> DEX_SWITCH;
    SimpleIntegerOption<uint32_t> DEX_TARGET_MAX;
    FloatingPointOption DEX_CLOSE_MINUTES;
    SimpleIntegerOption<uint16_t> DEX_FIRST_SCROLLS;
    SimpleIntegerOption<uint16_t> DEX_SCROLL_GAP_MS;

    StaticIvCalculator IV_CALC;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;
};



}
}
}
#endif
