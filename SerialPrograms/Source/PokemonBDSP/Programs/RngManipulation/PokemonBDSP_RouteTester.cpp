/*  BDSP Route Tester
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <string>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP_RngScripts.h"
#include "PokemonBDSP_RouteTester.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


RouteTester_Descriptor::RouteTester_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:RouteTester",
        STRING_POKEMON + " BDSP", "Route Tester",
        "",
        "Run a route written in short form (15L = Left 15 times, L3000 = hold Left 3 s) to "
        "check it before putting it into an RNG program.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::NONE,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


RouteTester::RouteTester()
    : ROUTE(
        false,
        std::string("<b>Route:</b><br>") + RNG_SCRIPT_HELP
            + "<br>Example: X W1500 + W2500 D6000 R6000 23L A W1000 A",
        LockMode::LOCK_WHILE_RUNNING,
        "", "X W1500 + W2500 D6000 R6000 23L A W1000 A"
    )
    , GAP_MS(
        "<b>Time After Each Press (ms):</b><br>Use the same value as the program the route "
        "is for (400 for the Ramanas Park route).",
        LockMode::LOCK_WHILE_RUNNING,
        400, 0, 10000
    )
    , REPEATS(
        "<b>Run It This Many Times:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1, 1, 1000
    )
{
    PA_ADD_OPTION(ROUTE);
    PA_ADD_OPTION(GAP_MS);
    PA_ADD_OPTION(REPEATS);
}


void RouteTester::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    Script route = parse_script(env.logger(), "Route", ROUTE, Milliseconds((uint16_t)GAP_MS));
    if (route.steps.empty()){
        throw UserSetupError(env.logger(), "The route is empty.");
    }
    env.log("Route: " + std::to_string(route.steps.size()) + " steps, about "
        + tostr_fixed(route.seconds(), 1) + " s each run.", COLOR_BLUE);

    uint16_t repeats = REPEATS;
    for (uint16_t c = 0; c < repeats; c++){
        run_script(env, context, "Run " + std::to_string(c + 1) + " of " + std::to_string(repeats), route);
    }
    env.log("Route finished.", COLOR_BLUE);
}



}
}
}
