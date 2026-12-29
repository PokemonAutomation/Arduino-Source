/*  BDSP Roamer Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <optional>
#include "CommonTools/VisualDetector.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_FlyPromptDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MapDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_PoketchDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/PokemonBDSP_TownBannerDetector.h"
#include "PokemonBDSP/Inference/Battles/PokemonBDSP_BattleMenuDetector.h"
#include "PokemonBDSP/Inference/Battles/PokemonBDSP_StartBattleDetector.h"
#include "PokemonBDSP/Programs/Eggs/PokemonBDSP_EggRoutines.h"
#include "PokemonBDSP_DaycareNavigation.h"
#include "PokemonBDSP_RoamerNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


namespace{

using DialogFinder = DetectorToFinder<ShortDialogDetector>;

//  Press A until a dialogue box comes up.
bool press_a_until_dialog(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    for (size_t tries = 0; tries < 4; tries++){
        pbf_press_button(context, BUTTON_A, 160ms, 0ms);
        context.wait_for_all_requests();
        ShortDialogWatcher dialog;
        if (wait_until(env.console, context, 2s, {{dialog}}) == 0){
            return true;
        }
    }
    return false;
}

//  Mash B until no dialogue box shows for "quiet".
bool mash_b_until_dialog_ends(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::chrono::milliseconds quiet
){
    DialogFinder finished("DialogFinished", DialogFinder::FinderType::GONE, quiet);
    return run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_B, 180s);
        },
        {{finished}}
    ) == 0;
}

//  Wait for the last area's banner to go away, so it isn't taken for the next one's.
bool wait_for_banner_gone(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    TownBannerWatcher gone(COLOR_RED, TownBannerWatcher::FinderType::GONE, 500ms);
    if (wait_until(env.console, context, 10s, {{gone}}) < 0){
        failure = "the area's banner did not go away";
        return false;
    }
    return true;
}

//  Step across the border between Sandgem Town and Route 202.
//  The new area's banner shows that it was crossed.
bool step_across_border(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    DpadPosition direction, std::string& failure
){
    if (!wait_for_banner_gone(env, context, failure)){
        return false;
    }
    //  After walking up to Route 202, the border is a few steps away.
    for (size_t tries = 0; tries < 6; tries++){
        //  The first press also has to turn the player around.
        //  Held that long when already facing the right way, it would take two steps.
        pbf_press_dpad(context, direction, tries == 0 ? 300ms : 160ms, 300ms);
        context.wait_for_all_requests();
        TownBannerWatcher banner;
        if (wait_until(env.console, context, 3s, {{banner}}) == 0){
            return true;
        }
        env.log_warning("No banner after a step. Taking another.");
    }
    failure = "could not cross between Sandgem Town and Route 202";
    return false;
}

//  From Route 202, step into Sandgem Town and back. The roaming Pokemon moves each time.
bool step_into_town_and_back(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    return step_across_border(env, context, DPAD_DOWN, failure)
        && step_across_border(env, context, DPAD_UP, failure);
}

//  The banner takes a moment to show, so walking up to Route 202 ends three steps past the border.
//  Go back down those steps without crossing the border, since the roaming Pokemon would move.
void step_back_to_border(ProControllerContext& context){
    //  The first press also has to turn the player around.
    pbf_press_dpad(context, DPAD_DOWN, 300ms, 500ms);
    pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
    pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
    //  Turn to face up again.
    pbf_press_dpad(context, DPAD_UP, 100ms, 500ms);
    context.wait_for_all_requests();
}

}


bool leave_mesprit_cave(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    //  Mesprit's dialogue box closes, and it is a while until the next one.
    DialogFinder closed("ShortDialogClosed", DialogFinder::FinderType::GONE, 500ms);
    if (wait_until(env.console, context, 10s, {{closed}}) < 0){
        env.log_warning("Mesprit's dialogue box was not seen to close.");
    }
    ShortDialogWatcher dialog;
    if (wait_until(env.console, context, 30s, {{dialog}}) < 0){
        failure = "nobody came to talk after Mesprit left";
        return false;
    }

    //  The box also goes away for a moment partway through, so it has to stay gone.
    if (!mash_b_until_dialog_ends(env, context, 5000ms)){
        failure = "the dialogue after Mesprit left did not end";
        return false;
    }

    env.log_info("Leaving the cave.", COLOR_BLUE);
    pbf_press_dpad(context, DPAD_RIGHT, 240ms, 500ms);
    pbf_press_dpad(context, DPAD_RIGHT, 240ms, 500ms);
    context.wait_for_all_requests();
    if (!walk_to_next_area(env.console, context, {0, -1}, ScreenFade::White)){
        failure = "could not leave the cave";
        return false;
    }
    context.wait_for(1000ms);
    return true;
}


bool leave_cresselia_clearing(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    //  Cresselia teleports away before the dialogue box comes up.
    ShortDialogWatcher dialog;
    if (wait_until(env.console, context, 15s, {{dialog}}) < 0){
        failure = "no dialogue came up after the timed A press";
        return false;
    }
    if (!mash_b_until_dialog_ends(env, context, 3000ms)){
        failure = "the dialogue after Cresselia left did not end";
        return false;
    }

    env.log_info("Collecting the feather.", COLOR_BLUE);
    //  Held longer than needed, since the feather blocks the way.
    pbf_press_dpad(context, DPAD_UP, 1000ms, 500ms);
    if (!press_a_until_dialog(env, context)){
        env.log_warning("The feather was not seen to be collected.");
    }else if (!mash_b_until_dialog_ends(env, context, 3000ms)){
        failure = "the dialogue after collecting the feather did not end";
        return false;
    }

    env.log_info("Leaving the clearing.", COLOR_BLUE);
    if (!walk_to_next_area(env.console, context, {0, -1}, ScreenFade::White)){
        failure = "could not leave the clearing";
        return false;
    }
    context.wait_for(1500ms);

    //  Walk to the sailor.
    //  These presses are held longer than needed, since each ends against something solid.
    pbf_press_dpad(context, DPAD_DOWN, 2000ms, 500ms);
    pbf_press_dpad(context, DPAD_LEFT, 1800ms, 500ms);
    pbf_press_dpad(context, DPAD_UP, 2000ms, 500ms);
    pbf_press_dpad(context, DPAD_LEFT, 3500ms, 500ms);
    pbf_press_dpad(context, DPAD_UP, 1500ms, 500ms);
    pbf_press_dpad(context, DPAD_LEFT, 1800ms, 500ms);
    pbf_press_dpad(context, DPAD_DOWN, 3200ms, 500ms);
    pbf_press_dpad(context, DPAD_RIGHT, 1400ms, 500ms);
    //  Nothing stops the player beside the sailor, so take two single steps.
    pbf_press_dpad(context, DPAD_DOWN, 240ms, 500ms);
    pbf_press_dpad(context, DPAD_DOWN, 240ms, 500ms);
    //  Turn to face him.
    pbf_press_dpad(context, DPAD_RIGHT, 240ms, 1000ms);
    context.wait_for_all_requests();

    env.log_info("Returning to Canalave City.", COLOR_BLUE);
    if (!press_a_until_dialog(env, context)){
        failure = "could not talk to the sailor";
        return false;
    }
    std::optional<ScreenFade> fade = run_until_faded(
        env.console, context,
        [](ProControllerContext& context){
            pbf_mash_button(context, BUTTON_A, 30s);
        }
    );
    if (!fade){
        failure = "the sailor did not set sail";
        return false;
    }
    //  The screen fades twice on the way.
    if (!wait_until_fades_end(env.console, context, *fade, 8000ms)){
        failure = "Canalave City did not show after sailing";
        return false;
    }
    return true;
}


bool show_small_poketch(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    for (size_t tries = 0; tries < 5; tries++){
        if (tries > 0){
            //  R switches between the small and large views, or brings the Poketch up.
            pbf_press_button(context, BUTTON_R, 160ms, 1000ms);
            context.wait_for_all_requests();
        }
        SmallPoketchWatcher poketch;
        if (wait_until(env.console, context, 2s, {{poketch}}) == 0){
            return true;
        }
    }
    failure = "the small Poketch did not show";
    return false;
}


bool fly_to_sandgem_town(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    FlyFrom from, std::string& failure
){
    env.log_info("Flying to Sandgem Town.", COLOR_BLUE);
    for (size_t tries = 0; tries < 3; tries++){
        if (tries > 0){
            //  Close the map and the menu.
            pbf_mash_button(context, BUTTON_B, 4s);
            context.wait_for_all_requests();
        }
        if (!open_menu_to(env.console, context, MenuCursorPosition::MAP)){
            env.log_warning("Could not select the Town Map in the menu.");
            continue;
        }
        pbf_press_button(context, BUTTON_A, 160ms, 0ms);
        context.wait_for_all_requests();
        MapWatcher map;
        if (wait_until(env.console, context, 8s, {{map}}) < 0){
            env.log_warning("The Town Map did not open.");
            continue;
        }
        context.wait_for(1000ms);

        //  The cursor starts where the player is.
        switch (from){
        case FlyFrom::LakeVerity:
            for (size_t c = 0; c < 4; c++){
                pbf_press_dpad(context, DPAD_RIGHT, 80ms, 500ms);
            }
            break;
        case FlyFrom::CanalaveCity:
            for (size_t c = 0; c < 5; c++){
                pbf_press_dpad(context, DPAD_RIGHT, 80ms, 500ms);
            }
            for (size_t c = 0; c < 4; c++){
                pbf_press_dpad(context, DPAD_DOWN, 80ms, 500ms);
            }
            break;
        case FlyFrom::Route202:
            for (size_t c = 0; c < 2; c++){
                pbf_press_dpad(context, DPAD_DOWN, 80ms, 500ms);
            }
            break;
        }
        context.wait_for_all_requests();
        FlyPromptWatcher prompt;
        if (wait_until(env.console, context, 2s, {{prompt}}) < 0){
            env.log_warning("The cursor is not on a place to fly to.");
            continue;
        }

        //  Choose the town, and wait to be asked about flying there.
        pbf_press_button(context, BUTTON_A, 160ms, 0ms);
        context.wait_for_all_requests();
        SelectionArrowFinder yes_no(env.console.overlay(), {0.50, 0.55, 0.40, 0.25}, COLOR_YELLOW);
        if (wait_until(env.console, context, 5s, {{yes_no}}) < 0){
            env.log_warning("The question about flying did not come up.");
            continue;
        }

        //  Say yes.
        DetectorToFinder<WhiteScreenDetector> faded("WhiteScreenWatcher", 0ms);
        int ret = run_until<ProControllerContext>(
            env.console, context,
            [](ProControllerContext& context){
                for (size_t c = 0; c < 5; c++){
                    pbf_press_button(context, BUTTON_A, 160ms, 1500ms);
                }
            },
            {{faded, 15ms}}
        );
        if (ret < 0){
            env.log_warning("The screen did not fade to fly.");
            continue;
        }
        if (!wait_until_shown(env.console, context, ScreenFade::White)){
            failure = "the screen stayed faded while flying";
            return false;
        }
        context.wait_for(2000ms);
        return true;
    }
    failure = "could not fly to Sandgem Town";
    return false;
}


bool walk_to_route_202(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    if (!wait_for_banner_gone(env, context, failure)){
        return false;
    }
    //  Right, then up to the border.
    pbf_press_dpad(context, DPAD_RIGHT, 1800ms, 500ms);
    context.wait_for_all_requests();
    TownBannerWatcher banner;
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            pbf_press_dpad(context, DPAD_UP, 12000ms, 0ms);
        },
        {{banner}}
    );
    if (ret < 0){
        failure = "did not reach Route 202 from Sandgem Town";
        return false;
    }
    return true;
}


bool wait_for_roamer_on_route_202(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    for (size_t trips = 0; trips < 500; trips++){
        if (trips > 0 && !step_into_town_and_back(env, context, failure)){
            return false;
        }
        //  Let the map catch up with the last move.
        context.wait_for(1000ms);
        MarkingMapRoute202Watcher roamer;
        if (wait_until(env.console, context, 4s, {{roamer}}) == 0){
            env.log_info(
                "The " + STRING_POKEMON + " is on Route 202, after " + std::to_string(trips) + " trip(s) into town.",
                COLOR_BLUE
            );
            if (trips == 0){
                step_back_to_border(context);
            }
            return true;
        }
        //  Without the Poketch, the icon would never be seen.
        if (!show_small_poketch(env, context, failure)){
            return false;
        }
    }
    failure = "the " + STRING_POKEMON + " never came to Route 202";
    return false;
}


bool enter_grass_with_repel(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    if (!use_first_bag_item(env.console, context, BagPocket::OtherItems)){
        failure = "could not use the Repel";
        return false;
    }
    pbf_press_dpad(context, DPAD_UP, 800ms, 1000ms);
    pbf_press_dpad(context, DPAD_LEFT, 1850ms, 500ms);
    context.wait_for_all_requests();
    return true;
}


GrassResult spin_in_grass(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure
){
    BattleMenuWatcher battle_menu(BattleType::STANDARD);
    StartBattleDetector battle_start(env.console.overlay());
    ShortDialogWatcher dialog;
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            egg_spin(context, false, 10min);
        },
        {{battle_start}, {battle_menu}, {dialog}}
    );
    switch (ret){
    case 0:
    case 1:
        env.log_info("An encounter started.", COLOR_BLUE);
        return GrassResult::Encounter;
    case 2:
        env.log_info("The Repel wore off.", COLOR_BLUE);
        if (!close_repel_messages(env, context)){
            failure = "could not close the Repel's messages";
            return GrassResult::Failed;
        }
        return GrassResult::RepelEnded;
    default:
        failure = "neither an encounter nor the end of the Repel came up in the grass";
        return GrassResult::Failed;
    }
}


}
}
}
