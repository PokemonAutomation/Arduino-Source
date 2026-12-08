/*  LZA Box Sorter
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */
#include <map>
#include <optional>
#include <sstream>
#include <algorithm>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonTools/StartupChecks/StartProgramChecks.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Inference/Pokemon_TypeReader.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "Pokemon/Resources/Pokemon_PokemonSlugs.h"
#include "Pokemon/Pokemon_BoxCursor.h"
#include "Pokemon/Pokemon_CollectedPokemonInfo.h"
#include "VideoGames/PokemonLZA/Inference/Boxes/PokemonLZA_BoxDetection.h"
#include "VideoGames/PokemonLZA/Inference/Boxes/PokemonLZA_BoxInfoDetector.h"
#include "VideoGames/PokemonLZA/Resources/PokemonLZA_AvailablePokemon.h"
#include "PokemonLZA_BoxSorter.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLZA{
using namespace Pokemon;



const size_t MAX_BOXES = 32;

BoxSorter_Descriptor::BoxSorter_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonLZA:BoxSorter",
        STRING_POKEMON + " Legends: Z-A", "Box Sorter",
        "Programs/PokemonLZA/BoxSorter.html",
        "Order boxes of " + STRING_POKEMON + ".",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_NoRestrictions,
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
    : NUM_BOXES(
        "<b>Number of Boxes to Sort:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        1, 1, MAX_BOXES
        )
    , SORT_TABLE(
          "<b>Sort Order Rules:</b><br>Sort order rules will be applied top to bottom.",
          {
            SortingRuleType::RegionalDexNo, 
            SortingRuleType::Shiny, 
            SortingRuleType::Alpha, 
            SortingRuleType::Gender
          },
          SortingRuleType::RegionalDexNo
    )
    , OUTPUT_FILE(
          false,
          "<b>Output File:</b><br>JSON file basename to catalogue box info found by the program.",
          LockMode::LOCK_WHILE_RUNNING,
          "box_order",
          "box_order"
          )
    , DRY_RUN(
          "<b>Dry Run:</b><br>Catalogue and make sorting plan without execution. Check output at <output_file>.json and <output_file>-sorted.json)",
          LockMode::LOCK_WHILE_RUNNING,
          false
          )
    , NOTIFICATIONS({
          &NOTIFICATION_PROGRAM_FINISH
      })
{
    PA_ADD_OPTION(NUM_BOXES); //number of boxes to check and sort
    PA_ADD_OPTION(SORT_TABLE);
    PA_ADD_OPTION(OUTPUT_FILE);
    PA_ADD_OPTION(DRY_RUN);
    PA_ADD_OPTION(NOTIFICATIONS);
}


//Move the cursor to the given coordinates, knowing current pos via the cursor struct
[[nodiscard]] BoxCursor move_cursor_to(SingleSwitchProgramEnvironment& env, ProControllerContext& context, const BoxCursor& cur_cursor, const BoxCursor& dest_cursor, bool holding_pokemon = false){

    std::ostringstream ss;
    ss << "Moving cursor from " << cur_cursor << " to " << dest_cursor;
    env.console.log(ss.str());

    Milliseconds GAME_DELAY = 240ms;
    // TODO: shortest path movement though pages, boxes
    for (size_t i = cur_cursor.box; i < dest_cursor.box; ++i){
        pbf_press_button(context, BUTTON_R, 80ms, GAME_DELAY + 240ms);
    }
    for (size_t i = dest_cursor.box; i < cur_cursor.box; ++i){
        pbf_press_button(context, BUTTON_L, 80ms, GAME_DELAY + 240ms);
    }

    BoxDetector box_detector(COLOR_RED, &env.console.overlay());
    box_detector.move_cursor(
        env.program_info(),
        env.console,
        context,
        (uint8_t)dest_cursor.row + 1,
        (uint8_t)dest_cursor.column,
        holding_pokemon
    );

    return dest_cursor;
}

void print_boxes_data(const std::vector<std::optional<CollectedPokemonInfo>>& boxes_data, SingleSwitchProgramEnvironment& env){
    std::ostringstream ss;
    for (const std::optional<CollectedPokemonInfo>& pokemon : boxes_data){
        ss << pokemon << "\n";
    }
    env.console.log(ss.str());
}

std::string create_overlay_info(const CollectedPokemonInfo& pokemon, const BoxDexNumberDetector& dex_number_detector){
    const std::string& display_name = get_pokemon_name(pokemon.name_slug).display_name();
    
    std::string overlay_log = dex_number_detector.dex_type() == DexType::HYPERSPACE ? "H" : "L";
    
    char dex_str[6];
    snprintf(dex_str, sizeof(dex_str), "%03d", dex_number_detector.dex_number());
    overlay_log += std::string(dex_str) + " " + display_name;
    if (pokemon.gender == StatsHuntGenderFilter::Male){
        overlay_log += " " + UNICODE_MALE;
    }else if (pokemon.gender == StatsHuntGenderFilter::Female){
        overlay_log += " " + UNICODE_FEMALE;
    }
    if (pokemon.shiny){
        overlay_log += " *";
    }
    if (pokemon.alpha){
        overlay_log += " " + UNICODE_ALPHA;
    }
    return overlay_log;
}

void sort(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::optional<CollectedPokemonInfo>> boxes_data,
    std::vector<std::optional<CollectedPokemonInfo>> boxes_sorted,
    BoxSorter_Descriptor::Stats& stats,
    BoxCursor& cur_cursor
){
    env.log("Start sorting...");
    env.log_to_ui("Start Sorting...");

    std::ostringstream ss;
    // this need to be separated into functions when I will redo the whole thing but I just wanted it to work

    // going thru the sorted list one by one and for each one go through the current pokemon layout to find the closest possible match to fill the slot
    for (size_t poke_nb_s = 0; poke_nb_s < boxes_sorted.size(); poke_nb_s++){
        if (boxes_sorted[poke_nb_s] == std::nullopt){ // we've hit the end of the sorted list.
            break;
        }
        for (size_t poke_nb = poke_nb_s; poke_nb < boxes_data.size(); poke_nb++){
            BoxCursor cursor_s(poke_nb_s);
            BoxCursor cursor(poke_nb);

            // ss << "Comparing " << boxes_data[poke_nb] << " at " << cursor << " to " << boxes_sorted[poke_nb_s] << " at " << cursor_s;
            // env.console.log(ss.str());
            // ss.str("");

            //check for a match and also check if the pokemon is not already in the slot
            stats.compare++;
            env.update_stats();
            if(boxes_sorted[poke_nb_s] == boxes_data[poke_nb] && poke_nb_s == poke_nb){ // Same spot no need to move.
                break;
            }
            if(boxes_sorted[poke_nb_s] == boxes_data[poke_nb]){
                ss << "Swapping " << boxes_data[poke_nb] << " at " << cursor << " and " << boxes_sorted[poke_nb_s] << " at " << cursor_s;
                env.console.log(ss.str());
                ss.str("");

                //moving cursor to the pokemon to pick it up
                bool holding_pokemon = false;
                cur_cursor = move_cursor_to(env, context, cur_cursor, cursor, holding_pokemon);
                pbf_press_button(context, BUTTON_Y, 80ms, 480ms);
                context.wait_for_all_requests();

                //moving to destination to place it or swap it
                holding_pokemon = true;
                cur_cursor = move_cursor_to(env, context, cur_cursor, cursor_s, holding_pokemon);
                pbf_press_button(context, BUTTON_Y, 80ms, 480ms);
                context.wait_for_all_requests();

                std::swap(boxes_data[poke_nb_s], boxes_data[poke_nb]);
                stats.swaps++;
                env.update_stats();

                break;
            }
        }
    }
}

// regional_number has already been validated against its dex by BoxDexNumberDetector.
static bool set_box_dex_info(CollectedPokemonInfo& pokemon, DexType dex, uint16_t regional_number){
    const bool hyperspace = dex == DexType::HYPERSPACE;
    const auto& regional_slugs = hyperspace ? HYPERSPACE_DEX_SLUGS() : LUMIOSE_DEX_SLUGS();
    const auto& species = regional_slugs[regional_number - 1];
    const auto& national = SLUGS_TO_NATIONAL_DEX();
    const auto match = national.find(species);
    if (match == national.end()){
        return false;
    }

    pokemon.name_slug = species;
    pokemon.national_dex_number = static_cast<uint16_t>(match->second);
    pokemon.regional_dex = hyperspace ? RegionalDex::HYPERSPACE : RegionalDex::LUMIOSE;
    pokemon.regional_dex_number = regional_number;
    return true;
}

static size_t legacy_dex_number(const CollectedPokemonInfo& pokemon){
    return pokemon.regional_dex_number
        + (pokemon.regional_dex == RegionalDex::HYPERSPACE ? LUMIOSE_DEX_SLUGS().size() : 0);
}

class Test_BoxSorterDexIdentity : public UnitTest{
public:
    Test_BoxSorterDexIdentity() : UnitTest("PokemonLZA::BoxSorterDexIdentity") {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        std::vector<SortingRule> preferences{{SortingRuleType::RegionalDexNo, false}};
        std::optional<CollectedPokemonInfo> lumiose{CollectedPokemonInfo{.preferences = &preferences}};
        std::optional<CollectedPokemonInfo> hyperspace{CollectedPokemonInfo{.preferences = &preferences}};
        if (!set_box_dex_info(*lumiose, DexType::LUMIOSE, 1) ||
            lumiose->name_slug != "chikorita" || lumiose->national_dex_number != 152 ||
            lumiose->regional_dex != RegionalDex::LUMIOSE || lumiose->regional_dex_number != 1 ||
            legacy_dex_number(*lumiose) != 1
        ){
            return "L001 must map to Chikorita with National Dex number 152 and export dex 1.";
        }
        if (!set_box_dex_info(*hyperspace, DexType::HYPERSPACE, 1) ||
            hyperspace->name_slug != "mankey" || hyperspace->national_dex_number != 56 ||
            hyperspace->regional_dex != RegionalDex::HYPERSPACE || hyperspace->regional_dex_number != 1 ||
            legacy_dex_number(*hyperspace) != LUMIOSE_DEX_SLUGS().size() + 1
        ){
            return "H001 must map to Mankey with National Dex number 56 and an offset export dex.";
        }
        if (!(lumiose < hyperspace) || hyperspace < lumiose){
            return "Regional Dex must place Lumiose before Hyperspace.";
        }
        preferences.front().reverse = true;
        if (!(hyperspace < lumiose) || lumiose < hyperspace){
            return "Reversing Regional Dex must place Hyperspace before Lumiose.";
        }
        preferences.front() = {SortingRuleType::NationalDexNo, false};
        if (!(hyperspace < lumiose) || lumiose < hyperspace){
            return "National Dex must place Mankey before Chikorita.";
        }
        preferences.front().reverse = true;
        if (!(lumiose < hyperspace) || hyperspace < lumiose){
            return "Reversing National Dex must place Chikorita before Mankey.";
        }

        hyperspace->national_dex_number = lumiose->national_dex_number;
        if (lumiose < hyperspace || hyperspace < lumiose){
            return "National Dex must leave equal National numbers tied.";
        }
        preferences.push_back({SortingRuleType::RegionalDexNo, false});
        if (!(lumiose < hyperspace) || hyperspace < lumiose){
            return "A following Regional Dex rule must break a National Dex tie.";
        }
        return true;
    }
};

void add_tests_BoxSorterDexIdentity(UnitTestDatabase& database){
    database.add<Test_BoxSorterDexIdentity>();
}

void BoxSorter::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StartProgramChecks::check_performance_class_wired_or_wireless(context);

    std::vector<SortingRule> sort_preferences = SORT_TABLE.preferences();
    if (sort_preferences.empty()){
        throw UserSetupError(env.console, "At least one sorting method selection needs to be made!");
    }

    BoxSorter_Descriptor::Stats& stats = env.current_stats<BoxSorter_Descriptor::Stats>();

    // vector that will store data for each slot
    std::vector<std::optional<CollectedPokemonInfo>> boxes_data;

    BoxCursor cur_cursor{static_cast<uint16_t>(NUM_BOXES-1), 0, 0};

    VideoOverlaySet video_overlay_set(env.console);

    std::ostringstream ss;

    Milliseconds VIDEO_DELAY = 400ms;

    BoxDetector box_detector(COLOR_RED, &env.console.overlay());
    // BoxPageInfoWatcher info_watcher(&env.console.overlay());
    // SomethingInBoxCellWatcher non_empty_watcher(COLOR_BLUE, &env.console.overlay());
    BoxShinyDetector shiny_detector(COLOR_RED, &env.console.overlay());
    BoxAlphaDetector alpha_detector(COLOR_RED, &env.console.overlay());
    const BoxGenderReader gender_reader;
    SomethingInBoxCellDetector non_empty_detector(COLOR_BLUE, &env.console.overlay());
    BoxDexNumberDetector dex_number_detector(env.console);

    box_detector.make_overlays(video_overlay_set);
    shiny_detector.make_overlays(video_overlay_set);
    alpha_detector.make_overlays(video_overlay_set);
    gender_reader.make_overlays(video_overlay_set);
    non_empty_detector.make_overlays(video_overlay_set);
    dex_number_detector.make_overlays(video_overlay_set);

    //cycle through each box
    for (size_t box_idx = 0; box_idx < NUM_BOXES; box_idx++){
        if(box_idx != 0){
            // Press button R to move to next box
            pbf_press_button(context, BUTTON_R, 80ms, VIDEO_DELAY + 800ms);
        }else{
            // Moving the cursor to the first slot in the box
            box_detector.move_cursor(env.program_info(), env.console, context, 1, 0);
        }

        context.wait_for_all_requests();
        const std::string log_msg = "Checking box " + std::to_string(box_idx+1) + "/" + std::to_string(NUM_BOXES);
        env.log(log_msg);
        env.console.overlay().add_log(log_msg);

        // Box grid to find empty slots (red boxes) and fill boxes_data with value to check or not for pokemon dex number

        ss << "\n";

        int num_empty_slots = 0;
        for (size_t row = 0; row < BOX_ROWS; row++){
            for (size_t column = 0; column < BOX_COLS; column++){
                box_detector.move_cursor(
                    env.program_info(),
                    env.console,
                    context,
                    (uint8_t)row + 1,
                    (uint8_t)column
                );
                
                pbf_wait(context, 100ms); // wait some time for the pokemon info to be updated
                context.wait_for_all_requests();
                VideoSnapshot screen = env.console.video().snapshot();

                if (non_empty_detector.detect(screen)){
                    stats.pkmn++;
                    env.update_stats();

                    StatsHuntGenderFilter gender = gender_reader.read(screen);

                    bool dex_number_detected = dex_number_detector.detect(screen);
                    if (!dex_number_detected){
                        std::ostringstream error;
                        error << "Box Sorter: Invalid "
                              << (dex_number_detector.dex_type() == DexType::HYPERSPACE ? "Hyperspace" : "Lumiose")
                              << " dex number " << dex_number_detector.dex_number_when_error()
                              << " at box " << box_idx + 1 << " of the scan, row " << row + 1
                              << ", column " << column + 1 << ".";
                        OperationFailedExceptionWithScreenshot::fire(
                            ErrorReportMode::SEND_ERROR_REPORT, error.str(), env.console
                        );
                    }

                    auto [primary_type, secondary_type] = read_pokemon_types(screen, ImageFloatBox(0.467, 0.256, 0.110, 0.041), PokemonTypeGeneration::GEN9);
                    CollectedPokemonInfo pokemon{
                        .preferences = &sort_preferences,
                        .shiny = shiny_detector.detect(screen),
                        .alpha = alpha_detector.detect(screen),
                        .gender = gender,
                        .primary_type = primary_type,
                        .secondary_type = secondary_type,
                    };
                    if (!set_box_dex_info(pokemon, dex_number_detector.dex_type(), dex_number_detector.dex_number())){
                        std::ostringstream error;
                        error << "Box Sorter: No National Dex mapping for "
                              << (dex_number_detector.dex_type() == DexType::HYPERSPACE ? "H" : "L")
                              << dex_number_detector.dex_number() << " at box " << box_idx + 1
                              << " of the scan, row " << row + 1 << ", column " << column + 1 << ".";
                        OperationFailedExceptionWithScreenshot::fire(
                            ErrorReportMode::SEND_ERROR_REPORT, error.str(), env.console
                        );
                    }
                    boxes_data.emplace_back(std::move(pokemon));
                    ss << "\u2705 " ;    //  checkbox
                    env.log_to_ui(create_overlay_info(*boxes_data.back(), dex_number_detector));
                }else{
                    stats.empty++;
                    num_empty_slots++;
                    env.log_to_ui("Empty Slot");
                    env.update_stats();
                    boxes_data.push_back(std::nullopt); //empty optional to make sorting easier later
                    ss << "\u274c " ;    //  "X"
                }
            }
            ss << "\n";
        }
        env.console.log(ss.str());
        env.log_to_ui("Empty: " + std::to_string(num_empty_slots) + "/30");
        ss.str("");
    } // end box_idx
        
    // copy boxes data to sort
    std::vector<std::optional<CollectedPokemonInfo>> boxes_sorted = boxes_data;

    // sorting copy of boxes_data
    std::sort(boxes_sorted.begin(), boxes_sorted.end());

    env.console.log("Current boxes data :");
    const std::string json_path_basename = OUTPUT_FILE;
    save_boxes_data_to_json(boxes_data, json_path_basename + ".json");

    env.log("Sorted boxes data :");
    print_boxes_data(boxes_sorted, env);
    save_boxes_data_to_json(boxes_sorted, json_path_basename + "-sorted.json");

    if (!DRY_RUN){
        sort(env, context, boxes_data, boxes_sorted, stats, cur_cursor);
    }

    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);

}

}
}
}
