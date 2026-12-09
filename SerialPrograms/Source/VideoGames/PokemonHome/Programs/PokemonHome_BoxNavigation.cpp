/*  Home Box Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <array>
#include <optional>
#include <sstream>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/Notifications/ProgramInfo.h"
#include "CommonFramework/Tools/ErrorDumper.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/VisualDetectors/FrozenImageDetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_BoxCursor.h"
#include "Pokemon/Resources/Pokemon_PokemonSlugs.h"
#include "Pokemon/Inference/Pokemon_TypeReader.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_AlphaDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_BallReader.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_BoxGenderDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_BoxViewDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_GigantamaxDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_MenuSelectionArrowDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_OriginMarkReader.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_ShinyDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_SummaryReader.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_SummaryScreenDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_TeraTypeReader.h"
#include "PokemonHome_BoxNavigator.h"
#include "PokemonHome_BoxNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{
using namespace Pokemon;


// Read current screen to find occupied and empty slots in the box.
// Add a placeholder value for each slot in order into `boxes_data`. For empty slot the value is just std::nullopt, while
// for the occupied slot it is an empty pokemon struct `CollectedPokemonInfo`.
// Return the (row, col) index of the first pokemon (aka non-empty) slot in the box.
static std::array<size_t, 2> find_occupied_slots_in_box(
    SingleSwitchProgramEnvironment& env,
    std::vector<std::optional<CollectedPokemonInfo>>& boxes_data,
    const std::vector<SortingRule>& sort_preferences)
{
    VideoSnapshot screen = env.console.video().snapshot();

    std::ostringstream ss;
    ss << "\n";

    std::array<size_t, 2> first_pokemon_slot = { SIZE_MAX, SIZE_MAX };

    int num_empty_slots = 0;
    for (size_t row = 0; row < BOX_ROWS; row++){
        for (size_t col = 0; col < BOX_COLS; col++){
            ImageFloatBox slot_box(0.06 + (0.072 * col), 0.2 + (0.105 * row), 0.03, 0.057);
            int current_box_value = (int)image_stddev(extract_box_reference(screen, slot_box)).sum();

            ss << current_box_value;

            //checking color to know if a pokemon is on the slot or not
            if (current_box_value < 10){
                num_empty_slots++;
                boxes_data.push_back(std::nullopt); //empty optional to make sorting easier later
                ss << "\u274c ";    //  "X"
            }
            else {
                if (first_pokemon_slot[0] == SIZE_MAX){
                    first_pokemon_slot = { row, col };
                }
                boxes_data.push_back(
                    CollectedPokemonInfo{
                        .preferences = &sort_preferences
                    }
                ); //default initialised pokemon to know there is a pokemon here that needs a value
                ss << "\u2705 ";    //  checkbox
            }
        }
        ss << "\n";
    }

    env.log_info(ss.str());
    env.log_to_ui("Empty: " + std::to_string(num_empty_slots) + "/30");

    return first_pokemon_slot;
}

// Read the current summary screen and assign various pokemon info into `cur_pokemon_info`
void read_summary_screen(
    SingleSwitchProgramEnvironment& env, 
    CollectedPokemonInfo& cur_pokemon_info, 
    Language ot_name_language, 
    Language home_language
){
    VideoOverlaySet video_overlay_set(env.console);

    ImageFloatBox pokemon_box(0.69, 0.18, 0.28, 0.46); // pokemon render pos
    ImageFloatBox type_box(0.615, 0.240, 0.071, 0.057); // Type symbols
    video_overlay_set.add(COLOR_DARK_BLUE, pokemon_box);
    video_overlay_set.add(COLOR_RED, type_box);

    GigantamaxDetector gmax_detector(COLOR_RED, &env.console.overlay());
    ShinyDetector shiny_detector(COLOR_RED, &env.console.overlay());
    AlphaDetector alpha_detector(COLOR_RED, &env.console.overlay());
    OriginMarkReader origin_mark_reader(COLOR_RED, &env.console.overlay());
    SummaryReader summary_reader(COLOR_RED);

    gmax_detector.make_overlays(video_overlay_set);
    shiny_detector.make_overlays(video_overlay_set);
    alpha_detector.make_overlays(video_overlay_set);
    origin_mark_reader.make_overlays(video_overlay_set);
    summary_reader.make_overlays(video_overlay_set);
    BoxGenderDetector::make_overlays(video_overlay_set);

    VideoSnapshot screen = env.console.video().snapshot();

    const int dex_number = summary_reader.read_national_dex(env.console, screen);
    if (dex_number <= 0 || dex_number > static_cast<int>(NATIONAL_DEX_SLUGS().size())){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "BoxSorter Check Summary: Unable to read a correct dex number, found: " + std::to_string(dex_number),
            env.console
        );
    }
    cur_pokemon_info.national_dex_number = static_cast<uint16_t>(dex_number);
    cur_pokemon_info.name_slug = NATIONAL_DEX_SLUGS()[dex_number - 1];

    const bool is_shiny = shiny_detector.detect(screen);
    cur_pokemon_info.shiny = is_shiny;

    cur_pokemon_info.gmax = gmax_detector.detect(screen);

    cur_pokemon_info.tera_type = read_pokemon_tera_type(screen);

    const bool is_alpha = alpha_detector.detect(screen);
    cur_pokemon_info.alpha = is_alpha;

    BallReader ball_reader(env.console);
    cur_pokemon_info.ball_slug = ball_reader.read_ball(screen);

    const StatsHuntGenderFilter gender = BoxGenderDetector::detect(screen);
    env.console.log_info("Gender: " + gender_to_string(gender), COLOR_GREEN);
    cur_pokemon_info.gender = gender;

    const int ot_id = summary_reader.read_original_trainer_id(env.console, screen);
    if (ot_id < 0 || ot_id > 999'999){
        dump_image(env.console, ProgramInfo(), "ReadSummary_OT", screen);
    }
    cur_pokemon_info.ot_id = ot_id;

    auto [primary_type, secondary_type] = read_pokemon_types(screen, type_box, PokemonTypeGeneration::GEN9);

    cur_pokemon_info.primary_type = primary_type;
    cur_pokemon_info.secondary_type = secondary_type;

    cur_pokemon_info.ot_name = summary_reader.read_original_trainer_name(
        ot_name_language, screen
    );

    const int level = summary_reader.read_level(env.console, screen);
    if (level < 0 || level > 100){
        dump_image(env.console, ProgramInfo(), "ReadSummary_Level", screen);
        env.console.log_warning("Failed to read level from summary screen.");
    }else{
        cur_pokemon_info.level = static_cast<uint8_t>(level);
    }

    if (home_language != Language::None){
        cur_pokemon_info.nature = summary_reader.read_nature(
            env.console, home_language, screen
        );
        cur_pokemon_info.ability = summary_reader.read_ability(
            env.console, home_language, screen
        );
    }

    cur_pokemon_info.origin_mark = origin_mark_reader.read_mark(screen);

    cur_pokemon_info.language_of_origin = summary_reader.read_language_of_origin(screen);

    env.log_to_ui(create_overlay_info(cur_pokemon_info));
    video_overlay_set.clear();

    // NOTE edit when adding new struct members (detections go here likely)
}

std::vector<std::optional<CollectedPokemonInfo>> scan_box_range(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    size_t first_box, size_t box_count,
    const std::vector<SortingRule>& sort_preferences, Language ot_name_language, Language home_language
){
    std::vector<std::optional<CollectedPokemonInfo>> boxes_data;
    boxes_data.reserve(box_count * BOX_ROWS * BOX_COLS);

    VideoOverlaySet video_overlay_set(env.console);
    BoxViewWatcher box_view_watcher(&env.console.overlay());
    SummaryScreenWatcher summary_screen_watcher(&env.console.overlay());

    for (size_t box_idx = 0; box_idx < box_count; box_idx++){
        const size_t box = first_box + box_idx;
        navigate_to_box_slot(env, context, {box, 0, 0});
        const std::string message = "Checking box " + std::to_string(box_idx + 1) + "/" + std::to_string(box_count);
        env.log_info(message);
        env.console.overlay().add_log(message);

        const auto first_pokemon_slot = find_occupied_slots_in_box(env, boxes_data, sort_preferences);
        if (first_pokemon_slot[0] == SIZE_MAX){
            continue;
        }

        navigate_to_box_slot(env, context, {box, first_pokemon_slot[0], first_pokemon_slot[1]});
        env.log_to_ui("Checking Summary...");

        MenuSelectionArrowWatcher menu_arrow_watcher(COLOR_RED);
        pbf_press_button(context, BUTTON_A, 80ms, 0ms);
        context.wait_for_all_requests();
        if (wait_until(env.console, context, 5s, {menu_arrow_watcher}) != 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT, "Could not detect the selection arrow in the HOME Pokémon menu.", env.console
            );
        }

        MenuSelectionArrowWatcher summary_arrow_watcher(COLOR_RED, menu_arrow_watcher.last_detected());
        pbf_press_dpad(context, DPAD_DOWN, 80ms, 0ms);
        context.wait_for_all_requests();
        if (wait_until(env.console, context, 5s, {summary_arrow_watcher}) != 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT, "Could not confirm that the HOME menu selection moved down to Check Summary.",
                env.console
            );
        }

        pbf_press_button(context, BUTTON_A, 80ms, 0ms);
        context.wait_for_all_requests();
        if (wait_until(env.console, context, 5s, {summary_screen_watcher}) != 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT, "Could not open the HOME summary screen.", env.console
            );
        }

        for (size_t row = 0; row < BOX_ROWS; row++){
            for (size_t column = 0; column < BOX_COLS; column++){
                auto& pokemon = boxes_data[to_global_index(box_idx, row, column)];
                if (!pokemon){
                    continue;
                }

                read_summary_screen(env, *pokemon, ot_name_language, home_language);

                pbf_press_button(context, BUTTON_R, 80ms, 300ms);
                context.wait_for_all_requests();
                FrozenImageDetector frozen(COLOR_GREEN, {0.388, 0.238, 0.109, 0.062}, 80ms, 20);
                frozen.make_overlays(video_overlay_set);
                wait_until(env.console, context, 5s, {frozen});
            }
        }

        std::ostringstream log;
        for (size_t row = 0; row < BOX_ROWS; row++){
            for (size_t column = 0; column < BOX_COLS; column++){
                log << "[" << row << ", " << column << "]: " << boxes_data[to_global_index(box_idx, row, column)] << "\n";
            }
        }
        env.log_debug(log.str());

        pbf_press_button(context, BUTTON_B, 80ms, 100ms);
        context.wait_for_all_requests();
        if (wait_until(env.console, context, 5s, {box_view_watcher}) != 0){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT, "Could not return to HOME Box View from the summary screen.", env.console
            );
        }
        video_overlay_set.clear();
    }

    return boxes_data;
}

static size_t append_box_sort_mismatches(
    std::ostream& report, const BoxSortRange& range, const std::vector<std::optional<CollectedPokemonInfo>>& observed
){
    size_t mismatches = 0;
    for (size_t slot = 0; slot < range.expected.size(); slot++){
        if (range.expected[slot] == observed[slot]){
            continue;
        }
        const BoxCursor cursor(slot);
        report << "Box " << range.first_box + cursor.box + 1
            << ", row " << cursor.row + 1 << ", column " << cursor.column + 1
            << ": expected " << range.expected[slot] << ", found " << observed[slot] << "\n";
        mismatches++;
    }
    return mismatches;
}

void verify_box_sort(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::initializer_list<BoxSortRange> ranges,
    const std::vector<SortingRule>& sort_preferences, Language ot_name_language, Language home_language
){
    env.log_info("Verifying the sorted HOME boxes...");
    env.log_to_ui("Verifying sorted boxes...");
    size_t mismatches = 0;
    std::ostringstream report;
    for (const BoxSortRange& range : ranges){
        const auto observed = scan_box_range(
            env, context, range.first_box, range.expected.size() / (BOX_ROWS * BOX_COLS),
            sort_preferences, ot_name_language, home_language
        );
        if (observed.size() != range.expected.size()){
            throw InternalProgramError(&env.logger(), PA_CURRENT_FUNCTION, "Expected a complete box range for verification.");
        }
        mismatches += append_box_sort_mismatches(report, range, observed);
    }

    if (mismatches != 0){
        env.log_error(report.str());
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::NO_ERROR_REPORT,
            "HOME sort verification found " + std::to_string(mismatches)
                + " mismatched slot(s). See the program log for their locations and contents.",
            env.console
        );
    }
    env.log_info("HOME sort verification passed.", COLOR_GREEN);
}

void print_boxes_data(const std::vector<std::optional<CollectedPokemonInfo>>& boxes_data, SingleSwitchProgramEnvironment& env){
    std::ostringstream ss;
    for (const std::optional<CollectedPokemonInfo>& pokemon : boxes_data){
        ss << pokemon << "\n";
    }
    env.console.log_debug(ss.str());
}

void exit_menus(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    BoxViewWatcher box_watcher(&env.console.overlay());
    int ret = run_until<ProControllerContext>(
        env.console, context,
        [](ProControllerContext& context){
            for (size_t i = 0; i < 20; i++){
                pbf_press_button(context, BUTTON_B, 80ms, 250ms);
                context.wait_for_all_requests();
            }
        },
        { box_watcher }
    );

    if (ret != 0){
        dump_image(env.console, ProgramInfo(), "SelectSquare", env.console.video().snapshot());
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT, "HomeBoxNavigation_ExitMenus(): could not find box view after 20 attempts", env.console
        );
    }

    // Page view can be detected as Box view. Extra B to ensure we are in box view and not page view.
    pbf_press_button(context, BUTTON_B, 80ms, 250ms);
    context.wait_for(250ms);
    context.wait_for_all_requests();
}

void switch_selection_mode(SingleSwitchProgramEnvironment& env, ProControllerContext& context, BoxSelectionMode desired_mode){
    context.wait_for_all_requests();
    const SelectionArrowDetector detector;
    auto selection = detector.detect(env.console.video().snapshot());
    if (!selection){
        exit_menus(env, context);
        selection = detector.detect(env.console.video().snapshot());
        if (!selection){
            dump_image(env.console, ProgramInfo(), "SelectionArrow", env.console.video().snapshot());
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::SEND_ERROR_REPORT,
                "HomeBoxNavigation_SwitchSelectionMode(): could not find selection arrow after exiting menus",
                env.console
            );
        }
    }
    if (selection->mode == desired_mode){
        return;
    }

    // ZL cycles Normal -> Relocate -> Multi -> Normal; ZR goes in reverse.
    const bool select_left =
        (selection->mode == BoxSelectionMode::Normal && desired_mode == BoxSelectionMode::Relocate)
        || (selection->mode == BoxSelectionMode::Relocate && desired_mode == BoxSelectionMode::Multi)
        || (selection->mode == BoxSelectionMode::Multi && desired_mode == BoxSelectionMode::Normal);
    pbf_press_button(context, select_left ? BUTTON_ZL : BUTTON_ZR, 80ms, 300ms);
    context.wait_for_all_requests();
}

}
}
}
