/*  BDSP Day Care Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_DaycareNavigation_H
#define PokemonAutomation_PokemonBDSP_DaycareNavigation_H

#include <stddef.h>
#include <string>
#include "Common/Cpp/Time.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Options/PokemonBDSP_ShortcutDirection.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  From the overworld, use the first item in "pocket".
bool use_first_bag_item(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, BagPocket pocket
);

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
//  Functions with return values are false if the in/out transition never happened.
void line_up_with_door(ProControllerContext& context);
bool exit_daycare(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
bool line_up_and_exit_daycare(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t tries
);
bool enter_daycare(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
bool walk_to_daycare_man(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    double* black_seconds = nullptr
);

//  Talk to the day care man until the Yes/No box appears.
//  Returns false if he never offers an egg.
bool reach_egg_selection(SingleSwitchProgramEnvironment& env, ProControllerContext& context);
bool collect_egg(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock b_time = WallClock::min(), Milliseconds yes_after_b = Milliseconds(0)
);
void take_egg(ProControllerContext& context);

//  Open the registered item wheel and pick the bike, which is in the "bike" slot.
//  Returns false if the wheel never opened or closed.
bool get_on_bike(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    ShortcutDirection bike, std::string& failure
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

//  Open the box screen from the party menu.
bool open_box(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

//  Save the game.
bool save_from_menu(SingleSwitchProgramEnvironment& env, ProControllerContext& context);


}
}
}
#endif
