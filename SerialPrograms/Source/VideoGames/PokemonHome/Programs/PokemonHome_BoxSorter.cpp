/*  Home Box Sorter
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

/* TODO ideas
read pokemon name and store the slug (easier to detect misread than reading a number)
Optimise the swapping algo
Add enum for ball ? Also, BDSP is reading from swsh data. Worth refactoring ?

ideas for more checks :
moves
stats
surname
"stamps"
*/

#include <optional>
#include <sstream>
#include <algorithm>
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonTools/StartupChecks/StartProgramChecks.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_BoxCursor.h"
#include "Pokemon/Pokemon_CollectedPokemonInfo.h"
#include "PokemonHome_BoxNavigation.h"
#include "PokemonHome_BoxNavigator.h"
#include "PokemonHome_BoxSorter.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{
using namespace Pokemon;


BoxSorter_Descriptor::BoxSorter_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonHome:BoxSorter",
        STRING_POKEMON + " Home", "Box Sorter",
        "Programs/PokemonHome/BoxSorter.html",
        "Order boxes of " + STRING_POKEMON + ".",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}
struct BoxSorter_Descriptor::Stats : public StatsTracker{
    Stats()
        : pkmn(m_stats["Pokemon"])
        , empty(m_stats["Empty Slots"])
        , compare(m_stats["Compares"])
        , swaps(m_stats["Swaps"])
    {
        m_display_order.emplace_back(Stat("Pokemon"));
        m_display_order.emplace_back(Stat("Empty Slots"));
        m_display_order.emplace_back(Stat("Compares"));
        m_display_order.emplace_back(Stat("Swaps"));
    }
    std::atomic<uint64_t>& pkmn;
    std::atomic<uint64_t>& empty;
    std::atomic<uint64_t>& compare;
    std::atomic<uint64_t>& swaps;
};
std::unique_ptr<StatsTracker> BoxSorter_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}

BoxSorter::BoxSorter()
    : BOX_NUMBER(
        "<b>Number of Boxes to Sort:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1, 1, MAX_HOME_BOXES
    )
    , HOME_LANGUAGE(
        "<b>Home Language:</b>",
        {
            Language::English,
            Language::Japanese,
            Language::Spanish,
            Language::French,
            Language::German,
            Language::Italian,
            Language::Korean,
            Language::ChineseSimplified,
            Language::ChineseTraditional,
        },
        LockMode::LOCK_WHILE_RUNNING
    )
    , SORT_TABLE(
          "<b>Sort Order Rules:</b><br>Sort order rules will be applied top to bottom.",
          {
              SortingRuleType::NationalDexNo,
              SortingRuleType::Level,
              SortingRuleType::Shiny,
              SortingRuleType::Gigantamax,
              SortingRuleType::Alpha,
              SortingRuleType::Ball_Slug,
              SortingRuleType::Gender,
              SortingRuleType::Nature,
              SortingRuleType::Ability,
              SortingRuleType::Origin_Mark,
              SortingRuleType::Language_of_Origin,
          }
    )
    , OUTPUT_FILE(
          false,
          "<b>Output File:</b><br>JSON file basename to catalogue box info found by the program.",
          LockMode::LOCK_WHILE_RUNNING,
          "box_order",
          "box_order"
    )
    , DRY_RUN(
          "<b>Dry Run:</b><br>Catalogue and make sorting plan without execution. Check output at &lt;output_file&gt;.json and &lt;output_file&gt;-sorted.json.",
          LockMode::LOCK_WHILE_RUNNING,
          false
    )
    , VERIFY_SORT(
        "<b>Verify Sort:</b><br>Rescan the sorted boxes and report any misplaced Pokémon.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , NOTIFICATIONS({
          &NOTIFICATION_PROGRAM_FINISH
    })
{
    PA_ADD_OPTION(BOX_NUMBER); //  number of box to check and sort
    PA_ADD_OPTION(HOME_LANGUAGE);
    PA_ADD_OPTION(SORT_TABLE);
    PA_ADD_OPTION(OUTPUT_FILE);
    PA_ADD_OPTION(DRY_RUN);
    if (STATIC_GLOBALS.DEVELOPER_MODE){
        PA_ADD_OPTION(VERIFY_SORT);
    }
    PA_ADD_OPTION(NOTIFICATIONS);
}

void sort(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::optional<CollectedPokemonInfo>> boxes_data,
    std::vector<std::optional<CollectedPokemonInfo>> boxes_sorted,
    BoxSorter_Descriptor::Stats& stats,
    size_t first_box
){
    env.log_info("Start sorting...");
    env.log_to_ui("Start Sorting...");

    std::ostringstream ss;
    //  this need to be separated into functions when I will redo the whole thing but I just wanted it to work

    //  going thru the sorted list one by one and for each one go through the current pokemon layout to find the closest possible match to fill the slot
    for (size_t poke_nb_s = 0; poke_nb_s < boxes_sorted.size(); poke_nb_s++){
        if (boxes_sorted[poke_nb_s] == std::nullopt){ //  we've hit the end of the sorted list.
            break;
        }
        for (size_t poke_nb = poke_nb_s; poke_nb < boxes_data.size(); poke_nb++){
            BoxCursor cursor_s(poke_nb_s);
            BoxCursor cursor(poke_nb);
            cursor_s.box += first_box;
            cursor.box += first_box;

            // ss << "Comparing " << boxes_data[poke_nb] << " at " << cursor << " to " << boxes_sorted[poke_nb_s] << " at " << cursor_s;
            // env.console.log(ss.str());
            // ss.str("");

            //  check for a match and also check if the pokemon is not already in the slot
            stats.compare++;
            env.update_stats();
            if(boxes_sorted[poke_nb_s] == boxes_data[poke_nb] && poke_nb_s == poke_nb){ //  Same spot no need to move.
                break;
            }
            if(boxes_sorted[poke_nb_s] == boxes_data[poke_nb]){
                ss << "Swapping " << boxes_data[poke_nb] << " at " << cursor << " and " << boxes_sorted[poke_nb_s] << " at " << cursor_s;
                env.console.log_info(ss.str());
                ss.str("");

                move_box_pokemon(env, context, cursor, cursor_s);

                std::swap(boxes_data[poke_nb_s], boxes_data[poke_nb]);
                stats.swaps++;
                env.update_stats();

                break;
            }
        }
    }
}

void BoxSorter::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StartProgramChecks::check_performance_class_wired_or_wireless(context);
    
    const std::vector<SortingRule> sort_preferences = SORT_TABLE.preferences();
    if (sort_preferences.empty()){
        throw UserSetupError(env.console, "At least one sorting method selection needs to be made!");
    }

    BoxSorter_Descriptor::Stats& stats = env.current_stats< BoxSorter_Descriptor::Stats>();

    exit_menus(env, context);
    switch_selection_mode(env, context, BoxSelectionMode::Normal);

    const BoxNumber start = read_current_box(env, context);
    const size_t first_box = start.number - 1;
    const size_t box_count = BOX_NUMBER;
    if (box_count > start.capacity - first_box){
        throw UserSetupError(env.logger(), "The selected range extends beyond the last available HOME box.");
    }

    const auto boxes_data = scan_box_range(
        env, context, first_box, box_count,
        sort_preferences, Language::None, HOME_LANGUAGE
    );

    //  copy boxes data to sort
    std::vector<std::optional<CollectedPokemonInfo>> boxes_sorted = boxes_data;

    //  sorting copy of boxes_data
    std::sort(boxes_sorted.begin(), boxes_sorted.end());

    env.log_debug("Current boxes data :");
    print_boxes_data(boxes_data, env);
    const std::string json_path_basename = OUTPUT_FILE;
    save_boxes_data_to_json(boxes_data, json_path_basename + ".json");

    env.log_debug("Sorted boxes data :");
    print_boxes_data(boxes_sorted, env);
    save_boxes_data_to_json(boxes_sorted, json_path_basename + "-sorted.json");

    if (!DRY_RUN){
        sort(env, context, boxes_data, boxes_sorted, stats, first_box);
        if (STATIC_GLOBALS.DEVELOPER_MODE && VERIFY_SORT){
            verify_box_sort(
                env, context, {{first_box, boxes_sorted}},
                sort_preferences, Language::None, HOME_LANGUAGE
            );
        }
    }

    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);

}

}
}
}
