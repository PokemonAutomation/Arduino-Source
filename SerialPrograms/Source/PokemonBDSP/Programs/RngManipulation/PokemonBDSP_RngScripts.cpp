/*  BDSP RNG Scripts
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <cctype>
#include <chrono>
#include "Common/Cpp/Exceptions.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "PokemonBDSP_RngScripts.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


const char* RNG_SCRIPT_HELP =
    "Steps separated by spaces. Short form: U D L R are the d-pad, A B X Y the buttons, "
    "+ and - Plus and Minus, H Home, HH a quick double Home (zoom), LB RB ZL ZR the "
    "shoulder buttons, W a wait. A number in front repeats it (15L = Left 15 times); a "
    "number after it is how long to hold it in ms (L3000 = hold Left 3 seconds, W2000 = "
    "wait 2 seconds). The long form still works too: UP, DOWN, LEFT, RIGHT, PLUS, MINUS, "
    "DOWN:6000, WALK_UP:800 (left stick), WAIT:2000. Every press and hold is followed by "
    "the Time After Each Press.";


double Script::seconds() const{
    double ret = 0;
    for (const ScriptStep& step : steps){
        ret += std::chrono::duration<double>(step.hold).count();
        if (step.kind != ScriptStep::Kind::WAIT){
            ret += std::chrono::duration<double>(gap).count();
        }
    }
    return ret;
}
//  The short form: an optional count, a name, an optional hold in ms.
//  "15L", "L3000", "2A", "W500", "HH". Returns false if "word" is not one.
struct ShortName{
    const char* name;
    ScriptStep::Kind kind;
    Button button;
    DpadPosition dpad;
};
static bool parse_short_step(
    const std::string& word, Milliseconds gap,
    std::vector<ScriptStep>& steps
){
    static const ShortName NAMES[] = {
        //  Longest first, so "HH" wins over "H" and "LB" over "L".
        {"HH", ScriptStep::Kind::DOUBLE_HOME, BUTTON_HOME, DPAD_NONE},
        {"LB", ScriptStep::Kind::BUTTON, BUTTON_L, DPAD_NONE},
        {"RB", ScriptStep::Kind::BUTTON, BUTTON_R, DPAD_NONE},
        {"ZL", ScriptStep::Kind::BUTTON, BUTTON_ZL, DPAD_NONE},
        {"ZR", ScriptStep::Kind::BUTTON, BUTTON_ZR, DPAD_NONE},
        {"U", ScriptStep::Kind::DPAD, BUTTON_A, DPAD_UP},
        {"D", ScriptStep::Kind::DPAD, BUTTON_A, DPAD_DOWN},
        {"L", ScriptStep::Kind::DPAD, BUTTON_A, DPAD_LEFT},
        {"R", ScriptStep::Kind::DPAD, BUTTON_A, DPAD_RIGHT},
        {"A", ScriptStep::Kind::BUTTON, BUTTON_A, DPAD_NONE},
        {"B", ScriptStep::Kind::BUTTON, BUTTON_B, DPAD_NONE},
        {"X", ScriptStep::Kind::BUTTON, BUTTON_X, DPAD_NONE},
        {"Y", ScriptStep::Kind::BUTTON, BUTTON_Y, DPAD_NONE},
        {"H", ScriptStep::Kind::BUTTON, BUTTON_HOME, DPAD_NONE},
        {"+", ScriptStep::Kind::BUTTON, BUTTON_PLUS, DPAD_NONE},
        {"-", ScriptStep::Kind::BUTTON, BUTTON_MINUS, DPAD_NONE},
        {"W", ScriptStep::Kind::WAIT, BUTTON_A, DPAD_NONE},
    };

    size_t i = 0;
    while (i < word.size() && std::isdigit((unsigned char)word[i])){
        i++;
    }
    std::string count_text = word.substr(0, i);
    for (const ShortName& entry : NAMES){
        std::string name = entry.name;
        if (word.compare(i, name.size(), name) != 0){
            continue;
        }
        std::string hold_text = word.substr(i + name.size());
        if (hold_text.find_first_not_of("0123456789") != std::string::npos){
            continue;
        }
        if (count_text.size() > 4 || hold_text.size() > 6){
            return false;
        }
        size_t count = count_text.empty() ? 1 : (size_t)std::stoul(count_text);
        ScriptStep step;
        step.kind = entry.kind;
        step.button = entry.button;
        step.dpad = entry.dpad;
        step.name = name + hold_text;
        if (entry.kind == ScriptStep::Kind::DOUBLE_HOME){
            step.hold = Milliseconds(200);
        }else if (!hold_text.empty()){
            step.hold = Milliseconds(std::stoul(hold_text));
        }else if (entry.kind == ScriptStep::Kind::WAIT){
            step.hold = gap;
        }
        for (size_t c = 0; c < count; c++){
            steps.emplace_back(step);
        }
        return true;
    }
    return false;
}


std::string Script::to_string() const{
    std::string ret;
    for (const ScriptStep& step : steps){
        ret += (ret.empty() ? "" : " ") + step.name;
    }
    return ret.empty() ? "nothing" : ret;
}


struct NamedButton{
    const char* name;
    Button button;
};
struct NamedDpad{
    const char* name;
    DpadPosition dpad;
};
struct NamedWalk{
    const char* name;
    double x;
    double y;
};


Script parse_script(Logger& logger, const std::string& label, const std::string& text, Milliseconds gap){
    static const NamedButton BUTTONS[] = {
        {"A", BUTTON_A}, {"B", BUTTON_B}, {"X", BUTTON_X}, {"Y", BUTTON_Y},
        {"L", BUTTON_L}, {"R", BUTTON_R}, {"ZL", BUTTON_ZL}, {"ZR", BUTTON_ZR},
        {"PLUS", BUTTON_PLUS}, {"MINUS", BUTTON_MINUS},
    };
    static const NamedDpad DPADS[] = {
        {"UP", DPAD_UP}, {"DOWN", DPAD_DOWN}, {"LEFT", DPAD_LEFT}, {"RIGHT", DPAD_RIGHT},
    };
    static const NamedWalk WALKS[] = {
        {"WALK_UP", 0, +1}, {"WALK_DOWN", 0, -1}, {"WALK_LEFT", -1, 0}, {"WALK_RIGHT", +1, 0},
        {"WALK_UP_LEFT", -1, +1}, {"WALK_UP_RIGHT", +1, +1},
        {"WALK_DOWN_LEFT", -1, -1}, {"WALK_DOWN_RIGHT", +1, -1},
    };

    Script script;
    script.gap = gap;
    std::string token;
    auto flush = [&](){
        if (token.empty()){
            return;
        }
        std::string upper = token;
        for (char& ch : upper){
            ch = (char)std::toupper((unsigned char)ch);
        }
        if (parse_short_step(upper, gap, script.steps)){
            token.clear();
            return;
        }
        std::string word = upper;
        bool has_ms = false;
        uint32_t ms = 0;
        size_t colon = upper.find(':');
        if (colon != std::string::npos){
            word = upper.substr(0, colon);
            std::string digits = upper.substr(colon + 1);
            if (digits.empty() || digits.size() > 6
                || digits.find_first_not_of("0123456789") != std::string::npos
            ){
                throw UserSetupError(logger,
                    label + ": \"" + token + "\" needs a number of ms after the colon, like WAIT:2000."
                );
            }
            ms = (uint32_t)std::stoul(digits);
            has_ms = true;
        }

        ScriptStep step;
        step.name = upper;
        if (has_ms){
            step.hold = Milliseconds(ms);
        }

        bool known = false;
        for (const NamedButton& b : BUTTONS){
            if (word == b.name){
                step.kind = ScriptStep::Kind::BUTTON;
                step.button = b.button;
                known = true;
                break;
            }
        }
        for (const NamedDpad& d : DPADS){
            if (!known && word == d.name){
                step.kind = ScriptStep::Kind::DPAD;
                step.dpad = d.dpad;
                known = true;
            }
        }
        for (const NamedWalk& w : WALKS){
            if (!known && word == w.name){
                step.kind = ScriptStep::Kind::STICK;
                step.x = w.x;
                step.y = w.y;
                known = true;
            }
        }
        if (!known && word == "WAIT"){
            step.kind = ScriptStep::Kind::WAIT;
            if (!has_ms){
                step.hold = gap;
            }
            known = true;
        }
        if (!known){
            throw UserSetupError(logger,
                label + ": \"" + token + "\" is not a step. " + RNG_SCRIPT_HELP
            );
        }
        if (step.kind == ScriptStep::Kind::STICK && !has_ms){
            throw UserSetupError(logger,
                label + ": \"" + token + "\" needs how long to walk, like WALK_UP:800."
            );
        }
        script.steps.emplace_back(step);
        token.clear();
    };
    for (char ch : text){
        if (ch == ' ' || ch == ',' || ch == '\t' || ch == '\n' || ch == '\r'){
            flush();
        }else{
            token += ch;
        }
    }
    flush();
    return script;
}


void run_script(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::string& label, const Script& script
){
    env.log(label + ": " + script.to_string() + ".");
    for (const ScriptStep& step : script.steps){
        switch (step.kind){
        case ScriptStep::Kind::BUTTON:
            pbf_press_button(context, step.button, step.hold, script.gap);
            break;
        case ScriptStep::Kind::DPAD:
            pbf_press_dpad(context, step.dpad, step.hold, script.gap);
            break;
        case ScriptStep::Kind::STICK:
            pbf_move_left_joystick(context, {step.x, step.y}, step.hold, script.gap);
            break;
        case ScriptStep::Kind::DOUBLE_HOME:
            pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
            pbf_press_button(context, BUTTON_HOME, 50ms, script.gap);
            break;
        default:
            pbf_wait(context, step.hold);
            break;
        }
    }
    context.wait_for_all_requests();
}




//  Tile centres measured from the author's menu screenshot, in 1920x1080 pixels.
//  Tested on two screenshots: the selected icon had 908 and 182 dark pixels,
//  every other tile 0 or 1.
static const int MENU_TILE_CX[4] = {476, 798, 1121, 1444};
static const int MENU_TILE_CY[2] = {231, 500};
static const int MENU_ICON_HALF = 90;

static bool find_menu_cursor(SingleSwitchProgramEnvironment& env, ProControllerContext& context, int& row, int& column){
    context.wait_for(std::chrono::milliseconds(300));
    VideoSnapshot snapshot = env.console.video().snapshot();
    if (!snapshot){
        return false;
    }
    ImageRGB32 frame = snapshot.frame->scale_to(1920, 1080);
    size_t best = 0, second = 0;
    std::string counts;
    for (int r = 0; r < 2; r++){
        for (int c = 0; c < 4; c++){
            size_t dark = 0;
            for (int y = MENU_TILE_CY[r] - MENU_ICON_HALF; y < MENU_TILE_CY[r] + MENU_ICON_HALF; y += 2){
                for (int x = MENU_TILE_CX[c] - MENU_ICON_HALF; x < MENU_TILE_CX[c] + MENU_ICON_HALF; x += 2){
                    uint32_t p = frame.pixel((size_t)x, (size_t)y);
                    if (((p >> 16) & 0xff) + ((p >> 8) & 0xff) + (p & 0xff) < 150){
                        dark++;
                    }
                }
            }
            counts += (counts.empty() ? "" : " ") + std::to_string(dark);
            if (dark > best){
                second = best;
                best = dark;
                row = r;
                column = c;
            }else if (dark > second){
                second = dark;
            }
        }
    }
    env.log("Menu tile dark pixels: " + counts + ". Cursor on row " + std::to_string(row + 1)
        + ", column " + std::to_string(column + 1) + ".");
    return best >= 50 && best >= 3 * (second < 1 ? 1 : second);
}

bool select_menu_tile(SingleSwitchProgramEnvironment& env, ProControllerContext& context, int row, int column){
    for (int attempt = 0; attempt < 3; attempt++){
        int r = 0, c = 0;
        if (!find_menu_cursor(env, context, r, c)){
            return false;
        }
        if (r == row && c == column){
            return true;
        }
        for (; r < row; r++){
            pbf_press_dpad(context, DPAD_DOWN, 80ms, 400ms);
        }
        for (; r > row; r--){
            pbf_press_dpad(context, DPAD_UP, 80ms, 400ms);
        }
        for (; c < column; c++){
            pbf_press_dpad(context, DPAD_RIGHT, 80ms, 400ms);
        }
        for (; c > column; c--){
            pbf_press_dpad(context, DPAD_LEFT, 80ms, 400ms);
        }
        context.wait_for_all_requests();
    }
    int r = 0, c = 0;
    return find_menu_cursor(env, context, r, c) && r == row && c == column;
}

}
}
}
