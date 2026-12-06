/*  BDSP Fossil Revival RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Re-find the RNG position from the player's blinks in the Oreburgh Mining
 *  Museum, where the people around also draw from the RNG every tick, pick the
 *  nearest advance that revives the fossil you want, then turn to the
 *  scientist, go through the dialogue and press the final A on time.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_FossilRevivalRng_H
#define PokemonAutomation_PokemonBDSP_FossilRevivalRng_H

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
#include "PokemonBDSP/Options/PokemonBDSP_ShortcutDirection.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class OverlayBoxScope;
namespace GameConsole{
    class ConsoleSystemSession;
}
namespace NintendoSwitch{
namespace PokemonBDSP{



class FossilRevivalRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    FossilRevivalRng_Descriptor();
};


class FossilRevivalRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = FossilRevivalRng_Descriptor;
    FossilRevivalRng(GameConsole::ConsoleSystemSession& system);
    ~FossilRevivalRng();

    //  Keeps the Eye Box drawn on the video while the settings are open.
    virtual void on_config_value_changed(void* object) override;

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;
    void run_revival(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
    //  Zoomed in, the edges of the picture can be dark, which is not a border problem.
    virtual void start_program_border_check(VideoStream&, FeedbackType) override{}

public:
    enum class EyeSource{
        CAPTURE,
        BEDROOM,
    };
    enum class KeepAwake{
        OFF,
        ZL,
        ZR,
        RIGHT_STICK,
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
    enum class GenderWanted{
        ANY,
        MALE,
        FEMALE,
    };
    enum class AbilityWanted{
        ANY,
        FIRST,
        SECOND,
    };

private:
    ImageFloatBox eye_box() const;
    void update_eye_preview();

    GameConsole::ConsoleSystemSession& m_system;
    Mutex m_preview_lock;
    std::unique_ptr<OverlayBoxScope> m_eye_preview;

    SectionDividerOption m_section_loop;
    StringOption SCRIPT_WALK_IN;
    StringOption SCRIPT_HAND_OVER;
    StringOption SCRIPT_HAND_OVER_REST;
    StringOption SCRIPT_OUT_AND_BACK;
    BooleanCheckBoxOption SEED_HERE;
    BooleanCheckBoxOption ZOOM_AND_STOP_FIDGET;
    BooleanCheckBoxOption ALIGN;
    StringOption SCRIPT_SHIFT;
    SimpleIntegerOption<uint8_t> CLOSE_ADVANCES;
    StringOption SCRIPT_TO_RECEIVED;
    BooleanCheckBoxOption FULL_LOOP;
    StringOption SCRIPT_AFTER_REVIVAL;
    SimpleIntegerOption<uint8_t> PARTY_SLOT;
    StringOption SCRIPT_EXIT;
    StringOption SCRIPT_FLY_BACK;
    SimpleIntegerOption<uint16_t> MAX_ATTEMPTS;

    SectionDividerOption m_section_watch;
    BooleanCheckBoxOption BUILT_IN_EYE;
    PlayerModelOption PLAYER_MODEL;
    SimpleIntegerOption<uint16_t> EYE_X;
    SimpleIntegerOption<uint16_t> EYE_Y;
    SimpleIntegerOption<uint16_t> EYE_WIDTH;
    SimpleIntegerOption<uint16_t> EYE_HEIGHT;
    EnumDropdownOption<EyeSource> EYE_SOURCE;
    SimpleIntegerOption<uint8_t> ADVANCES_PER_TICK;
    StringOption SEED0;
    StringOption SEED1;
    SimpleIntegerOption<uint64_t> SEARCH_MAX;

    SectionDividerOption m_section_pokemon;
    IntegerEnumDropdownOption FOSSIL;
    SimpleIntegerOption<uint16_t> TID;
    SimpleIntegerOption<uint16_t> SID;

    SectionDividerOption m_section_filter;
    EnumDropdownOption<ShinyWanted> SHINY_WANTED;
    SimpleIntegerOption<uint8_t> MIN_IV;
    IntegerEnumDropdownOption NATURE_WANTED;
    EnumDropdownOption<GenderWanted> GENDER_WANTED;
    EnumDropdownOption<AbilityWanted> ABILITY_WANTED;
    SimpleIntegerOption<uint16_t> MAX_WAIT_MINUTES;

    SectionDividerOption m_section_timing;
    SimpleIntegerOption<int64_t> REVIVAL_DELAY;
    SimpleIntegerOption<uint16_t> DIALOGUE_GAP_MS;
    SimpleIntegerOption<uint16_t> ROUTE_GAP_MS;
    SimpleIntegerOption<uint16_t> PRESS_LATENCY_MS;
    BooleanCheckBoxOption DRY_RUN;
    BooleanCheckBoxOption SLEEP_WHEN_DONE;
    EnumDropdownOption<AntiFidget> ANTI_FIDGET;
    SimpleIntegerOption<uint16_t> FIDGET_EVERY_SECONDS;
    SimpleIntegerOption<uint16_t> FIDGET_GAP_MS;
    EnumDropdownOption<KeepAwake> KEEP_AWAKE;
    SimpleIntegerOption<uint16_t> KEEP_AWAKE_MINUTES;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;
};



}
}
}
#endif
