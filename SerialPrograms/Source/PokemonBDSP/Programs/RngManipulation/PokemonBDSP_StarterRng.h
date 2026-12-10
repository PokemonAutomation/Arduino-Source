/*  BDSP Starter RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Papa Jefe's shiny starter method, automated from the Lake Verity cutscene:
 *  re-find the advance from Barry's blinks, pick the nearest advance that gives
 *  the starter you want, then play the Project_Xs "config_starter" timeline
 *  (Starly arrive, briefcase, final A) with the presses on time.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StarterRng_H
#define PokemonAutomation_PokemonBDSP_StarterRng_H

#include <memory>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "PokemonBDSP/Options/PokemonBDSP_PlayerModelOption.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class OverlayBoxScope;
namespace GameConsole{
    class ConsoleSystemSession;
}
namespace NintendoSwitch{
namespace PokemonBDSP{



class StarterRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    StarterRng_Descriptor();
};


class StarterRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = StarterRng_Descriptor;
    StarterRng(GameConsole::ConsoleSystemSession& system);
    ~StarterRng();

    //  Keeps the Eye Box drawn on the video while the settings are open.
    virtual void on_config_value_changed(void* object) override;

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

    enum class Outcome{
        FINISHED,       //  shiny, dry run, or nothing more to do
        NO_TARGET,      //  no reachable shiny for this seed
        NOT_SHINY,      //  the starter came out not shiny
    };
    Outcome run_once(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    virtual void start_program_border_check(VideoStream&, FeedbackType) override{}

public:
    enum class EyeSource{
        CAPTURE,
        STOCK,
    };
    enum class Starter{
        TURTWIG,
        CHIMCHAR,
        PIPLUP,
    };
    enum class ShinyWanted{
        ANY,
        SHINY,
        SQUARE,
    };

private:
    ImageFloatBox eye_box() const;
    ImageFloatBox bedroom_eye_box() const;
    void update_eye_preview();

    GameConsole::ConsoleSystemSession& m_system;
    Mutex m_preview_lock;
    std::unique_ptr<OverlayBoxScope> m_eye_preview;
    std::unique_ptr<OverlayBoxScope> m_bedroom_preview;

    StaticTextOption m_start_here;

    SectionDividerOption m_section_bedroom;
    BooleanCheckBoxOption FIND_SEED_IN_BEDROOM;
    PlayerModelOption PLAYER_MODEL;
    EnumDropdownOption<EyeSource> BEDROOM_EYE_SOURCE;
    SimpleIntegerOption<uint16_t> BEDROOM_EYE_X;
    SimpleIntegerOption<uint16_t> BEDROOM_EYE_Y;
    SimpleIntegerOption<uint16_t> BEDROOM_EYE_WIDTH;
    SimpleIntegerOption<uint16_t> BEDROOM_EYE_HEIGHT;
    BooleanCheckBoxOption WALK_TO_LAKE;
    BooleanCheckBoxOption READ_TEXT_BOXES;
    SimpleIntegerOption<uint16_t> WAIT_FOR_YOU_SECONDS;

    SectionDividerOption m_section_watch;
    StringOption SEED0;
    StringOption SEED1;
    SimpleIntegerOption<uint64_t> SEARCH_MIN;
    SimpleIntegerOption<uint64_t> SEARCH_MAX;
    SimpleIntegerOption<uint8_t> ADVANCES_PER_TICK;
    EnumDropdownOption<EyeSource> EYE_SOURCE;
    SimpleIntegerOption<uint16_t> EYE_X;
    SimpleIntegerOption<uint16_t> EYE_Y;
    SimpleIntegerOption<uint16_t> EYE_WIDTH;
    SimpleIntegerOption<uint16_t> EYE_HEIGHT;

    SectionDividerOption m_section_pokemon;
    EnumDropdownOption<Starter> STARTER;
    SimpleIntegerOption<uint16_t> TID;
    SimpleIntegerOption<uint16_t> SID;

    SectionDividerOption m_section_filter;
    EnumDropdownOption<ShinyWanted> SHINY_WANTED;
    SimpleIntegerOption<uint8_t> MIN_IV;
    IntegerEnumDropdownOption NATURE_WANTED;
    SimpleIntegerOption<uint16_t> MAX_WAIT_MINUTES;

    SectionDividerOption m_section_timeline;
    SimpleIntegerOption<uint16_t> TIMELINE_LEAD;
    SimpleIntegerOption<int64_t> FINAL_OFFSET;
    SimpleIntegerOption<uint16_t> STARLY_ADVANCES;
    SimpleIntegerOption<uint16_t> BRIEFCASE_ADVANCES;
    SimpleIntegerOption<uint8_t> BRIEFCASE_AFTER_BLINKS;
    SimpleIntegerOption<uint8_t> POKEMON_NPCS;

    SectionDividerOption m_section_presses;
    SimpleIntegerOption<uint16_t> TIMELINE_PRESS_DELAY_MS;
    StringOption SCRIPT_AFTER_STARLY;
    SimpleIntegerOption<uint16_t> BRIEFCASE_PRESS_DELAY_MS;
    SimpleIntegerOption<uint16_t> BRIEFCASE_OPEN_MS;
    SimpleIntegerOption<uint16_t> YES_PROMPT_TIMEOUT_MS;
    SimpleIntegerOption<uint16_t> YES_SETTLE_MS;
    SimpleIntegerOption<uint16_t> PRESS_GAP_MS;
    SimpleIntegerOption<uint16_t> WINDOW_MARGIN_MS;
    SimpleIntegerOption<uint16_t> PRESS_LATENCY_MS;
    BooleanCheckBoxOption CHECK_SHINY;
    BooleanCheckBoxOption DRY_RUN;
    BooleanCheckBoxOption RESET_IF_NO_TARGET;
    BooleanCheckBoxOption RESET_IF_NOT_SHINY;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;
};



}
}
}
#endif
