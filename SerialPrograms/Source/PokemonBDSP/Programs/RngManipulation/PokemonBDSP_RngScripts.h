/*  BDSP RNG Scripts
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Routes and dialogue written as text by the user, e.g.
 *  "WALK_UP:1000 WAIT:2000 A A", so a program can walk, fly and talk its way
 *  between RNG spots without hard-coded paths.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngScripts_H
#define PokemonAutomation_PokemonBDSP_RngScripts_H

#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


extern const char* RNG_SCRIPT_HELP;


struct ScriptStep{
    enum class Kind{
        BUTTON,
        DPAD,
        STICK,
        WAIT,
        DOUBLE_HOME,    //  two quick Home presses: the Switch zoom
    };
    Kind kind = Kind::WAIT;
    Button button = BUTTON_A;
    DpadPosition dpad = DPAD_UP;
    double x = 0;
    double y = 0;
    Milliseconds hold = Milliseconds(80);
    std::string name;
};

struct Script{
    std::vector<ScriptStep> steps;
    Milliseconds gap = Milliseconds(1200);

    double seconds() const;
    std::string to_string() const;
};

//  Throws UserSetupError naming "label" on a step it does not know.
Script parse_script(Logger& logger, const std::string& label, const std::string& text, Milliseconds gap);

//  With the X menu open: find which of its 4x2 tiles is selected (only the
//  selected icon is drawn in full colour with black outlines; the menu
//  remembers its cursor and wraps, so presses alone cannot) and press over
//  to (row, column): row 0 = Pokedex, Pokemon, Bag, Trainer Card; row 1 =
//  Town Map, Ball Capsules, Options, Mystery Gift. Returns false, having
//  pressed nothing, if the selected tile cannot be told apart.
bool select_menu_tile(SingleSwitchProgramEnvironment& env, ProControllerContext& context, int row, int column);

void run_script(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::string& label, const Script& script
);


}
}
}
#endif
