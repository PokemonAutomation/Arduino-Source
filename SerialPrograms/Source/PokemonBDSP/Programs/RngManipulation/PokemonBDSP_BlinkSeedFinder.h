/*  BDSP Blink Seed Finder
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Find the RNG seed from the player's blinks anywhere the player faces the
 *  camera and nothing else on screen blinks, with the eye captured from the
 *  screen instead of a stock bedroom image.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BlinkSeedFinder_H
#define PokemonAutomation_PokemonBDSP_BlinkSeedFinder_H

#include <functional>
#include <memory>
#include <string>
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "PokemonBDSP/Options/PokemonBDSP_PlayerModelOption.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
    class OverlayBoxScope;
namespace GameConsole{
    class ConsoleSystemSession;
}
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Capture an open eye straight from the screen. Retries if the capture lands
//  on a blink. Throws UserSetupError if no steady capture can be made.
ImageRGB32 capture_open_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& box
);

//  Watch one eye (captured from the screen, or the stock bedroom image for
//  "player_model") until the RNG state is solved. Only one roll per tick may
//  happen on screen: the watched eye's.
//  Built-in route: from the overworld, open the map with X then +, fly to
//  Ramanas Park, walk into a cave, and turn to face the camera. Throws
//  UserSetupError ("Please move to a spot where you can fly from.") when the
//  game refuses the flight, e.g. because the player is already in the park.
//  "on_step", if set, is told each step as it starts (for the video overlay).
using SeedFinderStep = std::function<void(const std::string& step)>;

void go_to_ramanas_cave(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const SeedFinderStep& on_step = nullptr
);

BlinkRecovery find_seed_from_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& box, uint8_t player_model, bool capture,
    const BlinkRecoveryConfig& config, BlinkCollectionDisplay& display,
    const SeedFinderStep& on_step = nullptr
);


//  Automatic Eye Box, shared with other blink programs (the method is the
//  Static Encounter RNG's, tested live there).
namespace EyeLocator{

enum class ScreenZoom{
    UNKNOWN,
    ZOOMED,
    UNZOOMED,
};
//  Looks for the Switch zoom's bar or border, majority of 5 frames.
ScreenZoom detect_screen_zoom(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

struct EyeFound{
    bool found = false;
    ImageFloatBox box;      //  0-1 of the frame
    double score = 0;
    std::string how;        //  what was matched, or why nothing was
};
//  Matches the stock eye template for "player_model" (both eyes, mirrored,
//  several scales) in the middle of the screen, then waits up to 15 s for a
//  blink there to confirm. A match of 0.70 or more counts without a blink.
//  "status", if set, is told each step (for the video overlay).
EyeFound find_player_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    uint8_t player_model, ScreenZoom zoom,
    const std::function<void(const std::string&)>& status = nullptr
);

}


class BlinkSeedFinder_Descriptor : public SingleSwitchProgramDescriptor{
public:
    BlinkSeedFinder_Descriptor();
};


class BlinkSeedFinder : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = BlinkSeedFinder_Descriptor;
    BlinkSeedFinder(GameConsole::ConsoleSystemSession& system);
    ~BlinkSeedFinder();

    virtual void on_config_value_changed(void* object) override;
    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;
    //  Zoomed in, the edges of the picture can be dark, which is not a border problem.
    virtual void start_program_border_check(VideoStream&, FeedbackType) override{}

public:
    enum class EyeSource{
        CAPTURE,
        BEDROOM,
    };
    enum class RouteChoice{
        NONE,
        RAMANAS_CAVE,
        CUSTOM,
    };

private:
    ImageFloatBox eye_box() const;
    void update_eye_preview();

    GameConsole::ConsoleSystemSession& m_system;
    Mutex m_preview_lock;
    std::unique_ptr<OverlayBoxScope> m_eye_preview;

    EnumDropdownOption<RouteChoice> ROUTE_CHOICE;
    StringOption ROUTE;
    SimpleIntegerOption<uint16_t> ROUTE_GAP_MS;
    PlayerModelOption PLAYER_MODEL;
    SimpleIntegerOption<uint16_t> EYE_X;
    SimpleIntegerOption<uint16_t> EYE_Y;
    SimpleIntegerOption<uint16_t> EYE_WIDTH;
    SimpleIntegerOption<uint16_t> EYE_HEIGHT;
    EnumDropdownOption<EyeSource> EYE_SOURCE;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;

    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;
};



}
}
}
#endif
