/*  Clothing Buyer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonLA_ClothingBuyer.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLA{
    using namespace Pokemon;


ClothingBuyer_Descriptor::ClothingBuyer_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonLA:ClothingBuyer",
        STRING_POKEMON + " LA", "Clothing Buyer",
        "Programs/PokemonLA/ClothingBuyer.html",
        "Buy out all the clothing in the store.",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::NONE,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}


ClothingBuyer::ClothingBuyer()
    : CATEGORY_ROTATION(
        "<b>Rotate Categories:</b><br>This slows down the program, but ensures it will cover all categories.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
{
    PA_ADD_OPTION(CATEGORY_ROTATION);
}


void ClothingBuyer::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  Connect the controller.
    require_player(env.console, context, BUTTON_LCLICK);

    while (true){
        //  If this clothing is not bought:
        //  Press A to pop purchase dialogue
        //  Press A to confirm purchase
        //  Press B to not wear it
        //  Press B to clear dialogue

        //  If this clothing is already bought:
        //  Press A to do nothing
        //  Press A to do nothing
        //  Press B to be asked whether to leave menu
        //  Press B to not leave

        pbf_press_button(context, BUTTON_A, 80ms, 960ms);
        pbf_press_button(context, BUTTON_A, 80ms, 1040ms);
        pbf_press_button(context, BUTTON_B, 80ms, 960ms);
        pbf_press_button(context, BUTTON_B, 80ms, 480ms);

        //  Move to the next clothing in the same category
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 320ms);

        //  Move to the next category
        if (CATEGORY_ROTATION){
            pbf_press_button(context, BUTTON_R, 80ms, 320ms);
        }
    }
}




}
}
}
