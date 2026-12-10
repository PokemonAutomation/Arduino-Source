/*  BDSP Starter Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/Battles/PokemonBDSP_EndBattleDetector.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP_StarterNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


const Milliseconds AFTER_BRIEFCASE = 4000ms;
//  About how long navigate_to_pre_briefcase() takes. It now waits on dialogue
//  boxes, so this is a typical figure rather than an exact one.
const Milliseconds PRE_BRIEFCASE_DURATION = 21000ms;
const Milliseconds PROMPT_ANIMATION = 1000ms;


std::vector<BdspEyeTemplate> bedroom_eyes(){
    return {
        BdspEyeTemplate{
            "Player",
            {0.4784, 0.4616, 0.0063, 0.0259},
            {0.4708, 0.4500, 0.0214, 0.0491},
        },
    };
}

//  Barry's roll comes first in each tick, then the player's.
std::vector<BdspEyeTemplate> lake_eyes(){
    return {
        BdspEyeTemplate{
            "Player",
            {0.5081, 0.4569, 0.0130, 0.0231},
            {0.5026, 0.4472, 0.0240, 0.0426},
            1,
        },
        BdspEyeTemplate{
            "Rival",
            {0.5563, 0.4602, 0.0130, 0.0231},
            {0.5521, 0.4528, 0.0214, 0.0380},
            0,
        },
    };
}


uint8_t starter_cursor_steps(BdspStarter starter){
    switch (starter){
    case BdspStarter::Turtwig:  return 0;
    case BdspStarter::Chimchar: return 1;
    case BdspStarter::Piplup:   return 2;
    }
    return 0;
}

const char* starter_slug(BdspStarter starter){
    switch (starter){
    case BdspStarter::Turtwig:  return "turtwig";
    case BdspStarter::Chimchar: return "chimchar";
    case BdspStarter::Piplup:   return "piplup";
    }
    throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Unknown starter.");
}

const Pokemon::BaseStats& starter_base_stats(BdspStarter starter){
    //  Order: HP, Atk, Def, SpA, SpD, Spe.
    static const Pokemon::BaseStats TURTWIG {55, 68, 64, 45, 55, 31};
    static const Pokemon::BaseStats CHIMCHAR{44, 58, 44, 58, 44, 61};
    static const Pokemon::BaseStats PIPLUP  {53, 51, 53, 61, 56, 40};
    switch (starter){
    case BdspStarter::Turtwig:  return TURTWIG;
    case BdspStarter::Chimchar: return CHIMCHAR;
    case BdspStarter::Piplup:   return PIPLUP;
    }
    return TURTWIG;
}

//  behind the house to the north
void navigate_bedroom_to_skip_spot(Logger& logger, ProControllerContext& context){
    logger.log("Leaving the bedroom for the spot where advances pass quickly.");
    pbf_mash_button(context, BUTTON_B, 1000ms); // exit dialogue with the Switch
    pbf_wait(context, 1000ms);
    pbf_press_dpad(context, DPAD_RIGHT, 1200ms, 1500ms);
    pbf_press_dpad(context, DPAD_DOWN, 2300ms, 500ms);
    pbf_press_dpad(context, DPAD_LEFT, 1100ms, 1000ms);
    pbf_press_dpad(context, DPAD_DOWN, 750ms, 4000ms);
    pbf_press_dpad(context, DPAD_LEFT, 850ms, 1000ms);
    pbf_press_dpad(context, DPAD_UP, 4100ms, 1000ms);
    pbf_press_dpad(context, DPAD_RIGHT, 950ms, 500ms);
    context.wait_for_all_requests();
}


void navigate_skip_spot_to_lakefront(Logger& logger, ProControllerContext& context){
    logger.log("Walking from the skip spot to the lakefront.");
    pbf_press_dpad(context, DPAD_LEFT, 1350ms, 500ms);
    pbf_press_dpad(context, DPAD_UP, 5000ms, 0ms);

    //  Clearing the dialogue with Barry
    pbf_mash_button(context, BUTTON_B, 5000ms);
    pbf_wait(context, 1000ms);

    pbf_press_dpad(context, DPAD_UP, 600ms, 1000ms);
    pbf_press_dpad(context, DPAD_LEFT, 8500ms, 1000ms);
    pbf_press_dpad(context, DPAD_UP, 1950ms, 1000ms);
    context.wait_for_all_requests();
}


void navigate_to_lake_blinks(Logger& logger, ProControllerContext& context){
    logger.log("Walking into the lake, then advancing to the lake blink position.");
    pbf_move_left_joystick(context, {0.0, 1.0}, 1600ms, 0ms);

    pbf_wait(context, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 4000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 2000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 2500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 5500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 4500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);
    context.wait_for_all_requests();
}

//  Press A through Barry's lines until both characters walk over to the tall grass
static bool advance_to_grass_walk(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context
){
    for (size_t c = 0; c < 10; c++){
        pbf_press_button(context, BUTTON_A, 100ms, 600ms);
        context.wait_for_all_requests();

        ShortDialogWatcher dialog;
        if (wait_until(env.console, context, 1500ms, {{dialog}}) < 0){
            env.log("Walk into the grass seen after " + std::to_string(c + 1) + " press(es).");
            return true;
        }
    }
    return false;
}

void navigate_to_pre_briefcase(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Advancing to the pre-briefcase position.");

    //  Dismiss the first dialogue box after walking to the grass, 
    //  then wait for the next one
    pbf_wait(context, 1500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 1000ms);
    context.wait_for_all_requests();
    {
        ShortDialogWatcher dialog;
        wait_until(env.console, context, 5000ms, {{dialog}});
        pbf_wait(context, 500ms);
        context.wait_for_all_requests();
    }

    if (advance_to_grass_walk(env, context)){
        //  Wait for the first box after the walk.
        ShortDialogWatcher dialog;
        wait_until(env.console, context, 8000ms, {{dialog}});
        pbf_wait(context, 500ms);
    }else{
        env.log("Did not see the walk into the grass. Waiting a fixed time instead.", COLOR_ORANGE);
        pbf_wait(context, 4000ms);
    }
    pbf_press_button(context, BUTTON_A, 100ms, 1800ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);
    context.wait_for_all_requests();
}


const Milliseconds BRIEFCASE_PRESS_TO_STARLY_READY =
    80ms + AFTER_BRIEFCASE + 100ms;
const Milliseconds SELECT_PRESS_TO_CONFIRM_READY =
    80ms + PROMPT_ANIMATION + 100ms + 200ms;

static Milliseconds starly_press_to_select_ready(BdspStarter starter){
    return 80ms + 5500ms + 100ms + 1200ms
        + starter_cursor_steps(starter) * (100ms + 600ms);
}


//  The whole blind button press sequence
bool issue_starter_sequence(
    ProControllerContext& context,
    BdspStarter starter,
    double starly_seconds,
    double select_seconds,
    double confirm_seconds,
    std::string& failure_reason
){
    auto to_ms = [](double seconds){
        return std::chrono::duration_cast<Milliseconds>(
            std::chrono::duration<double>(seconds)
        );
    };

    //  Where the run stands after each fixed stretch, 
    //  measured from the moment the briefcase press is completed
    Milliseconds starly_at = to_ms(starly_seconds);
    Milliseconds select_at = to_ms(select_seconds);
    Milliseconds confirm_at = to_ms(confirm_seconds);
    Milliseconds after_dialog = BRIEFCASE_PRESS_TO_STARLY_READY;
    Milliseconds after_starly = starly_at + starly_press_to_select_ready(starter);
    Milliseconds after_select = select_at + SELECT_PRESS_TO_CONFIRM_READY;

    auto too_tight = [&](const char* what, Milliseconds needed, Milliseconds have){
        failure_reason = std::string(what) + " is scheduled "
            + std::to_string((needed - have).count())
            + " ms before the navigation ahead of it can finish";
        return false;
    };
    if (starly_at < after_dialog){
        return too_tight("the Starly press", after_dialog, starly_at);
    }
    if (select_at < after_starly){
        return too_tight("the selecting press", after_starly, select_at);
    }
    if (confirm_at < after_select){
        return too_tight("the confirming press", after_select, confirm_at);
    }

    //  The briefcase press
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);

    //  Past the briefcase dialogue
    pbf_wait(context, AFTER_BRIEFCASE);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);

    //  The Starly press
    pbf_wait(context, starly_at - after_dialog);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);

    //  Open the briefcase and hover over the chosen ball
    pbf_wait(context, 5500ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);
    pbf_wait(context, 1200ms);
    for (uint8_t c = 0; c < starter_cursor_steps(starter); c++){
        pbf_press_dpad(context, DPAD_RIGHT, 100ms, 600ms);
    }

    //  The selecting press, then the cursor onto "Yes"
    pbf_wait(context, select_at - after_starly);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    pbf_wait(context, PROMPT_ANIMATION);
    pbf_press_dpad(context, DPAD_UP, 100ms, 200ms);

    //  The confirming press
    pbf_wait(context, confirm_at - after_select);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);

    //  battle start
    pbf_wait(context, 3000ms);
    pbf_press_button(context, BUTTON_A, 100ms, 0ms);

    context.wait_for_all_requests();
    return true;
}


//  Where the blind run leaves off. Feedback-driven, since nothing past the
//  confirming press is timed against the RNG.
bool clear_starter_battle(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Mashing A through the battle.");
    EndBattleWatcher battle_over;
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_A, 180s);
        },
        {{battle_over}}
    );
    if (ret < 0){
        env.log("The battle never ended.", COLOR_RED);
        return false;
    }
    env.log("Battle over.");
    return true;
}


double seconds_to_move_to_starter(BdspStarter starter){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        starly_press_to_select_ready(starter) - 80ms
    ).count();
}

// kept as short as the prompt animation allows to avoid extra blinks from the starter
double seconds_from_select_to_confirm(){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        SELECT_PRESS_TO_CONFIRM_READY + 100ms
    ).count();
}


double seconds_to_pre_briefcase(){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        PRE_BRIEFCASE_DURATION
    ).count();
}


double seconds_from_briefcase_to_starly_ready(){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        BRIEFCASE_PRESS_TO_STARLY_READY
    ).count();
}


bool open_menu(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Mashing B through dialogue, trying the menu as we go.");
    MenuWatcher menu(COLOR_RED, true);
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            for (size_t c = 0; c < 40; c++){
                pbf_press_button(context, BUTTON_B, 100ms, 700ms);
                pbf_press_button(context, BUTTON_B, 100ms, 700ms);
                pbf_press_button(context, BUTTON_X, 100ms, 1200ms);
            }
        },
        {{menu}}
    );
    if (ret < 0){
        env.log("Never got back to the overworld menu.", COLOR_RED);
        return false;
    }
    env.log("Menu is open.");
    return true;
}


bool open_starter_summary(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    for (size_t attempt = 0; attempt < 3; attempt++){
        env.log("Moving the menu cursor to the party, then opening it.");
        if (!move_menu_cursor_to(env.console, context, MenuCursorPosition::POKEMON)){
            env.log("Could not move the menu cursor to the party.", COLOR_RED);
            return false;
        }
        pbf_press_button(context, BUTTON_A, 160ms, 1500ms);

        pbf_press_button(context, BUTTON_A, 100ms, 1000ms);
        context.wait_for_all_requests();

        SelectionArrowFinder arrow(env.console, {0.360, 0.110, 0.200, 0.290}, COLOR_RED);
        if (wait_until(env.console, context, 10s, {{arrow}}) >= 0){
            break;
        }
        if (attempt + 1 >= 3){
            env.log("Never reached the party from the menu.", COLOR_RED);
            return false;
        }
        env.log("That was not the party. Backing out and trying again.", COLOR_ORANGE);
        bool back_at_menu = false;
        for (size_t c = 0; c < 5 && !back_at_menu; c++){
            pbf_press_button(context, BUTTON_B, 160ms, 1000ms);
            context.wait_for_all_requests();
            MenuWatcher menu(COLOR_RED, true);
            back_at_menu = wait_until(env.console, context, 2s, {{menu}}) >= 0;
        }
        if (!back_at_menu){
            env.log("Backing out never returned to the menu.", COLOR_RED);
            return false;
        }
    }

    env.log("Opening the summary.");
    pbf_press_button(context, BUTTON_A, 100ms, 2000ms);
    context.wait_for_all_requests();

    env.log("Moving to the Trainer Memo page.");
    pbf_press_dpad(context, DPAD_RIGHT, 100ms, 1500ms);
    context.wait_for_all_requests();
    return true;
}


bool navigate_to_summary(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    return open_menu(env, context)
        && open_starter_summary(env, context);
}


bool read_observed_pokemon(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    Language language,
    const Pokemon::BaseStats& base_stats,
    uint8_t level,
    bool shiny,
    bool shiny_known,
    BdspObservedPokemon& observed
){
    if (!navigate_to_summary(env, context)){
        env.log("Could not reach the summary, so this attempt says nothing about timing.",
            COLOR_ORANGE);
        return false;
    }
    read_open_summary(env, context, language, shiny, shiny_known, observed);
    observed.base_stats = base_stats;
    observed.level = level;
    return true;
}



}
}
}
