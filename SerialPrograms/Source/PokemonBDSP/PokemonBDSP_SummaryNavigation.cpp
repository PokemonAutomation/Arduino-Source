/*  BDSP Summary Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_NatureChecker.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP_SummaryNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


bool navigate_to_party_summary(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t party_slot
){
    if (party_slot > 6){
        return false;
    }
    if (!open_menu_to(env.console, context, MenuCursorPosition::POKEMON)){
        env.log_warning("Could not move the menu cursor to the party.");
        return false;
    }
    pbf_press_button(context, BUTTON_A, 160ms, 1500ms);

    if (party_slot == 0){
        //  Up from the first party member wraps around to the last one.
        pbf_press_dpad(context, DPAD_UP, 160ms, 500ms);
    }else{
        //  The party is shown two to a row.
        size_t index = party_slot - 1;
        if (index % 2 != 0){
            pbf_press_dpad(context, DPAD_RIGHT, 160ms, 500ms);
        }
        for (size_t row = 0; row < index / 2; row++){
            pbf_press_dpad(context, DPAD_DOWN, 160ms, 500ms);
        }
    }
    pbf_press_button(context, BUTTON_A, 100ms, 1000ms);
    context.wait_for_all_requests();

    //  The options next to the selected party member.
    SelectionArrowFinder arrow(env.console, {0.360, 0.110, 0.600, 0.700}, COLOR_RED);
    if (wait_until(env.console, context, 10s, {{arrow}}) < 0){
        env.log_warning("The party member's options never appeared.");
        return false;
    }

    env.log_info(party_slot == 0
        ? std::string("Opening the summary of the last party member.")
        : "Opening the summary of party slot " + std::to_string(party_slot) + ".");
    pbf_press_button(context, BUTTON_A, 100ms, 2000ms);
    pbf_press_dpad(context, DPAD_RIGHT, 100ms, 1500ms);
    context.wait_for_all_requests();
    return true;
}


bool read_summary_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, bool& shiny,
    VideoSnapshot* page
){
    SummaryReader reader;
    pbf_press_dpad(context, DPAD_LEFT, 100ms, 1500ms);
    context.wait_for_all_requests();
    //  Extra time for the page to finish drawing.
    context.wait_for(1000ms);

    VideoSnapshot info = env.console.video().snapshot();
    bool known = info && reader.read_shiny(env.logger(), info, shiny);
    if (page != nullptr){
        *page = info;
    }
    if (known){
        env.log_info(
            shiny ? "The summary shows the shiny sparkle." : "The summary shows no shiny sparkle.",
            COLOR_BLUE
        );
    }else{
        env.log_warning("Could not read the shiny sparkle from the summary.");
    }

    pbf_press_dpad(context, DPAD_RIGHT, 100ms, 1500ms);
    context.wait_for_all_requests();
    return known;
}


void read_open_summary(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    Language language,
    bool shiny,
    bool shiny_known,
    BdspObservedPokemon& observed
){
    SummaryReader reader;

    //  2nd page: nature and gender. Extra time for the page to finish drawing.
    context.wait_for_all_requests();
    context.wait_for(1000ms);
    VideoSnapshot memo = env.console.video().snapshot();
    observed.nature = reader.read_nature(env.logger(), language, memo);
    observed.gender = reader.read_gender(env.logger(), memo);
    observed.gender_known = observed.gender != Pokemon::BdspGender::Genderless;

    //  3rd page: stats
    pbf_press_dpad(context, DPAD_RIGHT, 100ms, 1500ms);
    context.wait_for_all_requests();
    context.wait_for(1000ms);
    VideoSnapshot skills = env.console.video().snapshot();
    observed.stats = reader.read_stats(env.logger(), skills);
    observed.shiny = shiny;
    observed.shiny_known = shiny_known;

    auto stat = [](int16_t value){
        return value < 0 ? std::string("?") : std::to_string(value);
    };
    bool nature_read = observed.nature != Pokemon::NatureCheckerValue::UnableToDetect;
    std::string message = "Read from the summary: nature "
        + (nature_read
            ? Pokemon::NATURE_CHECKER_VALUE_STRINGS().get_string(observed.nature)
            : std::string("UNREAD"))
        //  Genderless species have no gender to read.
        + (observed.gender_known
            ? ", gender " + std::string(Pokemon::bdsp_gender_name(observed.gender))
            : std::string())
        + ", stats " + stat(observed.stats.hp) + "/" + stat(observed.stats.attack)
        + "/" + stat(observed.stats.defense) + "/" + stat(observed.stats.spatk)
        + "/" + stat(observed.stats.spdef) + "/" + stat(observed.stats.speed) + ".";
    if (nature_read){
        env.log_info(message, COLOR_BLUE);
    }else{
        env.log_warning(message);
    }
}


}
}
}
