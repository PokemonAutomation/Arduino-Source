/*  BDSP Day Care Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_DaycareNavigation_H
#define PokemonAutomation_PokemonBDSP_DaycareNavigation_H

#include <stddef.h>
#include <stdint.h>
#include <chrono>
#include <string>
#include "Common/Cpp/Time.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Options/PokemonBDSP_ShortcutDirection.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Facing the Day Care Lady at the counter, leave "count" party members (1 or 2) with her.
//  The first party member is skipped.
bool drop_off_parents(SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t count);

//  Run left and right along the counter row until the repel runs out and its message appears.
//  Returns false if no dialogue box appears.
bool walk_until_repel_ends(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

//  Close the messages that come up when the repel runs out.
//  Returns false if a message is still up.
bool close_repel_messages(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

//  Exiting/entering the day care.
//  These are false if the in/out transition never happened.
bool line_up_and_exit_daycare(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t tries
);
bool enter_daycare(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
bool walk_to_daycare_man(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    double* black_seconds = nullptr
);

bool collect_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock b_time = WallClock::min(), Milliseconds yes_after_b = Milliseconds(0)
);

//  Spin on the bike until the egg hatches.
//  If the egg never hatches, returns false and sets a "failure" reason.
bool hatch_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, Milliseconds timeout, std::string& failure
);

//  Go back inside after an egg hatches.
bool return_to_daycare_counter(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, std::string& failure
);

//  Pick up the second parent from the Day Care Lady.
bool pick_up_parent(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

//  Spin on the bike until the egg hatches, listening for the shiny sound.
//  Returns true if it was heard, with "shiny_screenshot" set to the screen at that moment.
//  Throws if the egg does not hatch.
bool hatch_egg_listening_for_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, std::chrono::minutes timeout, VideoSnapshot& shiny_screenshot
);

//  After a hatch: put the hatched Pokemon in "box_slot" of the box,
//  counted from 0 across each row, go back into the Day Care, take the parent back and save.
//  This ends where the program starts.
//  Throws if any of that fails.
void keep_hatched_pokemon(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, uint8_t box_slot
);

}
}
}
#endif
