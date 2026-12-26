/*  Box Sorter
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonTools/StartupChecks/StartProgramChecks.h"
#include "Pokemon/Pokemon_CollectedPokemonInfo.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonFRLG_BoxOrganization.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Navigation.h"
#include "PokemonFRLG_BoxSorter.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace Pokemon;

namespace{

constexpr uint16_t MAX_BOXES = 14;

}

BoxSorter_Descriptor::BoxSorter_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonFRLG:BoxSorter",
        Pokemon::STRING_POKEMON + " FRLG", "Box Sorter",
        "Programs/PokemonFRLG/BoxSorter.html",
        "Sort boxes of " + STRING_POKEMON + ". Start in Move " + STRING_POKEMON +
        " with an empty hand in the first box to sort.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}


std::unique_ptr<StatsTracker> BoxSorter_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}

BoxSorter::BoxSorter()
    : LANGUAGE(
        "<b>Game Language:</b><br>Select the language of your game so the program can read "
        + STRING_POKEMON + " species names, natures, and abilities.",
        {
            Language::English,
            Language::Japanese,
            Language::Spanish,
            Language::French,
            Language::German,
            Language::Italian,
        },
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , NUM_BOXES(
        "<b>Number of Boxes to Sort:</b><br>Starting with the current box and continuing to the right.",
        LockMode::LOCK_WHILE_RUNNING, 1, 1, MAX_BOXES
    )
    , SORT_TABLE(
        "<b>Sort Order Rules:</b><br>Sort order rules will be applied top to bottom.",
        {
            SortingRuleType::NationalDexNo,
            SortingRuleType::Level,
            SortingRuleType::Gender,
            SortingRuleType::Shiny,
            SortingRuleType::Ball_Slug,
            SortingRuleType::Nature,
            SortingRuleType::Ability,
        }
    )
    , DRY_RUN(
        "<b>Dry Run:</b><br>Scan boxes and write frlg-box_order.json and "
        "frlg-box_order-sorted.json without moving any " + STRING_POKEMON + ".",
        LockMode::LOCK_WHILE_RUNNING, false
    )
    , NOTIFICATIONS({&NOTIFICATION_PROGRAM_FINISH, &NOTIFICATION_ERROR_FATAL})
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(NUM_BOXES);
    PA_ADD_OPTION(SORT_TABLE);
    PA_ADD_OPTION(DRY_RUN);
    PA_ADD_OPTION(NOTIFICATIONS);
}

void BoxSorter::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    home_black_border_check(env.console, context);

    const std::vector<SortingRule> preferences = SORT_TABLE.preferences();
    if (preferences.empty()){
        throw UserSetupError(env.console, "Select at least one sorting rule.");
    }

    auto& stats = env.current_stats<BoxSorter_Descriptor::Stats>();
    BoxOrganizationScan scan = scan_box_data(env, context, LANGUAGE, preferences, (uint16_t)NUM_BOXES);
    const auto& boxes_data = scan.boxes_data;

    // Stable ordering avoids unnecessary moves for Pokemon with identical sort keys.
    auto boxes_sorted = boxes_data;
    std::stable_sort(boxes_sorted.begin(), boxes_sorted.end());
    const BoxSortingPlan plan = make_box_sorting_plan(boxes_data, boxes_sorted);
    stats.compares += plan.compares;
    env.update_stats();
    save_boxes_data_to_json(boxes_data, "frlg-box_order.json");
    save_boxes_data_to_json(boxes_sorted, "frlg-box_order-sorted.json");
    env.log_info("Saved current and sorted box catalogues.");

    if (DRY_RUN){
        env.log_info("Dry run complete.");
        send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
        return;
    }

    env.log_info("Start sorting...");
    execute_box_sorting_plan(env, context, plan, scan.cursor, scan.mode);

    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}


}
}
}
