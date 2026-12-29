/*  Shiny Hunt - Hyperspace Legendary
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/ImageHSV32.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewHSV32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonTools/Images/ImageFilter.h"
#include "CommonTools/StartupChecks/VideoResolutionCheck.h"
#include "ML/Inference/ML_YOLODetector.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "NintendoSwitch/Inference/NintendoSwitch_ConsoleTypeDetector.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonLA/Inference/Sounds/PokemonLA_ShinySoundDetector.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_ButtonDetector.h"
#include "VideoGames/PokemonLZA/Inference/PokemonLZA_HyperspaceCalorieDetector.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_BasicNavigation.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_GameEntry.h"
#include "VideoGames/PokemonLZA/Programs/PokemonLZA_HyperspaceNavigation.h"

#include "PokemonLZA_ShinyHunt_HyperspaceLegendary.h"

namespace PokemonAutomation {
namespace NintendoSwitch {
namespace PokemonLZA {

using namespace Pokemon;
using ML::YOLOWatcher;
using DetectionBox = ML::YOLOSession::DetectionBox;


ShinyHunt_HyperspaceLegendary_Descriptor::ShinyHunt_HyperspaceLegendary_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonLZA:ShinyHunt-HyperspaceLegendary", STRING_POKEMON + " LZA",
        "Hyperspace Legendary",
        "Programs/PokemonLZA/ShinyHunt-HyperspaceLegendary.html",
        "Shiny hunt legendary " + STRING_POKEMON + " in Hyperspace.",
        PanelQualityStanding::OFFICIAL,
        ProgramControllerClass::StandardController_NoRestrictions, FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

class ShinyHunt_HyperspaceLegendary_Descriptor::Stats : public StatsTracker{
public:
    Stats()
        : spawns(m_stats["Spawns"])
        , game_resets(m_stats["Game Resets"])
        , shinies(m_stats["Shiny Sounds"])
        , errors(m_stats["Errors"])
    {
        m_display_order.emplace_back("Spawns");
        m_display_order.emplace_back("Game Resets");
        m_display_order.emplace_back("Shiny Sounds");
        m_display_order.emplace_back("Errors", HIDDEN_IF_ZERO);
    }

    std::atomic<uint64_t>& spawns;
    std::atomic<uint64_t>& game_resets;
    std::atomic<uint64_t>& shinies;
    std::atomic<uint64_t>& errors;
};

std::unique_ptr<StatsTracker> ShinyHunt_HyperspaceLegendary_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}


ShinyHunt_HyperspaceLegendary::ShinyHunt_HyperspaceLegendary()
    : SHINY_DETECTED("Shiny Detected", "", "2000 ms", ShinySoundDetectedAction::STOP_PROGRAM)
    , LEGENDARY("<b>Legendary " + STRING_POKEMON + ":</b>",
        {
            {Legendary::LATIAS, "latias", "Latias: Shuttle Run"},
            {Legendary::LATIAS_ALT, "latias-game-reset", "Latias: Game Reset"},
            {Legendary::LATIOS, "latios", "Latios: Game Reset"},
            {Legendary::COBALION, "cobalion", "Cobalion: Shuttle Run"},
            {Legendary::TERRAKION, "terrakion", "Terrakion: Shuttle Run"},
            {Legendary::VIRIZION,  "virizion",  "Virizion: Shuttle Run"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        Legendary::LATIAS
    )
    , MIN_CALORIE_TO_CATCH(
        "<b>Minimum Cal. Reserved to Catch Legendary:</b><br>If applicable, the program will stop refreshing the Legendary spawn to give this amount of Calorie left for catching the Legendary."
        "<br>NOTE: use 5-star donut for best catch chance and enough time in the Legendary hyperspace."
        "<br>NOTE: not required for Game Reset programs."
        "<br>Cal. per sec: 1 Star: 1 Cal./s, 2 Star: 1.6 Cal./s, 3 Star: 3.5 Cal./s, 4 Star: 7.5 Cal./s, 5 Star: 10 Cal./s",
        LockMode::UNLOCK_WHILE_RUNNING,
        600, 0, 9999 //  default, min, max
    )
    , LATIAS_VISUAL_SHINY_THRESHOLD(
        "<b>Latias Visual Shiny Threshold Value:</b><br>Applies only to the Latias Game Reset program. This value is used to evaluate whether a shiny or regular Latias is detected."
        "<br>NOTE: Increase this threshold to decrease the sensitivity of the detector (decreasing the false negative rate and true positive rate)."
        "<br>NOTE: The default value of 18 typically works fine. However, some setups/capture cards may result in occasional false positives. If this issue occurs, try increasing the value in increments of 5.",
        LockMode::LOCK_WHILE_RUNNING,
        18, 0, 100 //  default, min, max
    )
    , NOTIFICATION_STATUS("Status Update", true, false, std::chrono::seconds(3600))
    , NOTIFICATIONS({
        &NOTIFICATION_STATUS,
        &SHINY_DETECTED.NOTIFICATIONS,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_RECOVERABLE,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_STATIC(SHINY_REQUIRES_AUDIO);
    PA_ADD_OPTION(LEGENDARY);
    PA_ADD_OPTION(MIN_CALORIE_TO_CATCH);
    PA_ADD_OPTION(LATIAS_VISUAL_SHINY_THRESHOLD);
    PA_ADD_OPTION(SHINY_DETECTED);
    PA_ADD_OPTION(NOTIFICATIONS);
}

namespace{

//  Save on the rooftop, facing the Latias spawning platform, but without having it spawned
//  Note that this program is different from other PLZA legendary programs in that it uses image analysis to identify the shiny.
//  Additionally, respawning is accomplished by resetting the game, so there is no need to track calories.
bool hunt_latias_alt(SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& LATIAS_VISUAL_SHINY_THRESHOLD)
{
    stats.spawns++;
    pbf_press_button(context, BUTTON_Y, 160ms, 2000ms);
    context.wait_for_all_requests();

    //  Capture an image of the screen region that Latias should spawn in and visually assess whether it's shiny.
    VideoSnapshot full_image = env.console.video().snapshot();
    ImagePixelBox latias_search_zone = ImagePixelBox(
        static_cast<size_t>(full_image->width() * 0.4),
        static_cast<size_t>(full_image->height() * 0.2),
        static_cast<size_t>(full_image->width() * 0.6),
        static_cast<size_t>(full_image->height() * 0.4)
    );
    ImageViewRGB32 cropped_image = extract_box_reference(full_image, latias_search_zone);
    ImageHSV32 cropped_hsv_image = ImageHSV32(cropped_image);
    ImageViewHSV32 cropped_hsv_image_view = ImageViewHSV32(
        cropped_hsv_image.data(),
        cropped_hsv_image.bytes_per_row(),
        cropped_hsv_image.width(),
        cropped_hsv_image.height()
    );
    ImageRGB32 filtered_image_nonshiny = to_blackwhite_hsv32_range(
        cropped_hsv_image_view, false,
        0xffe76051, 0xffffffd2
    );
    ImageRGB32 filtered_image_shiny = to_blackwhite_hsv32_range(
        cropped_hsv_image_view, false,
        0xff0d3d51, 0xff37ffd2
    );
    double nonshiny_result = 100 * image_average(filtered_image_nonshiny).r;
    double shiny_result = 100 * image_average(filtered_image_shiny).r;
    
    /*filtered_image_nonshiny.save("filtered_nonshiny.png");
    filtered_image_shiny.save("filtered_shiny.png");
    cropped_image.save("cropped.png");
    env.console.log("Saved images for Latias reset", COLOR_MAGENTA);*/
    env.console.log_info(std::format("Score for non-shiny Latias: {} (considered non-shiny if over 18)", nonshiny_result), COLOR_MAGENTA);
    env.console.log_info(std::format("Score for shiny Latias: {0} (considered shiny if over {1})", shiny_result, 0+LATIAS_VISUAL_SHINY_THRESHOLD), COLOR_MAGENTA);

    env.update_stats();

    //  For now, return true (triggering program stop) if a shiny is detected or a non-shiny is not detected
    if (nonshiny_result < 18 || shiny_result > LATIAS_VISUAL_SHINY_THRESHOLD){
        env.console.log_info("Shiny Latias identified or regular Latias not identified. Stopping program.", COLOR_MAGENTA);
        return true;
    }else{
        env.console.log_info("Non-shiny Latias identified. Resetting the game.", COLOR_MAGENTA);
        return false;
    }
}


//  Start at the ladder up to Latias and use it to fix the position and camera angle
//  Run a route to the other side of the roof and begin a shuttle run to respawn Latias repeatedly
//  Route back to the ladder when calories are low
void hunt_latias_route(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& MIN_CALORIE_TO_CATCH)
{
    //  Start at the ladder and use it to fix the position and camera angle
    detect_interactable(env.console, context);
    pbf_press_button(context, BUTTON_A, 160ms, 1200ms);
    pbf_move_left_joystick(context, {0, -0.5}, 80ms, 1200ms);

    //  Roll backwards to align against the edge of the Munna roof
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Roll left on the overhang to get to the far corner
    ssf_press_left_joystick(context, {-0.5, 0}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    //  Slightly longer due to falling off a ledge
    pbf_press_button(context, BUTTON_Y, 100ms, 1200ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    //  Roll to align against the bulkhead
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Roll down the corridor next to the bulkhead
    ssf_press_left_joystick(context, {0, -0.5}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Roll towards the corner of the Kirlia rooftop
    ssf_press_left_joystick(context, {-0.5, 0}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Rolling at this angle puts you at the very edge of the lower corner roof, at the start of the reset path
    ssf_press_left_joystick(context, {-0.20, +0.5}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    //  Fall down 2 roof levels
    pbf_press_button(context, BUTTON_Y, 100ms, 1200ms);

    //  Adjust the camera angle to face the direction of the reset path
    pbf_move_left_joystick(context, {+0.357, +0.5}, 500ms, 500ms);
    pbf_press_button(context, BUTTON_L, 80ms, 160ms);

    //  Climb up from the overhang to the lower corner rooftop
    pbf_move_left_joystick(context, {0, +1}, 500ms, 1200ms);

    //  Start of actual reset cycle
    while (true){
        //  Roll to the edge of the lower corner rooftop
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

        //  Climb onto the upper rooftop
        pbf_move_left_joystick(context, {0, +1}, 500ms, 1200ms);

        //  Roll forward and align against the far chimney
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        //  Latias spawns here

        context.wait_for_all_requests();
        stats.spawns++;
        env.update_stats();

        //  Roll back to the start on the lower corner rooftop
        ssf_press_left_joystick(context, {0, -0.5}, 0ms, 500ms, 0ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1200ms);
        //  Latias despawns here

        //  Turn back around to face the chimney
        ssf_press_left_joystick(context, {0, +0.5}, 0ms, 500ms, 0ms);

        const uint16_t min_calorie = MIN_CALORIE_TO_CATCH + 55 * 10;
        if (check_calorie(env.console, context, min_calorie)){
            break;
        }
    }

    //  Roll and climb onto the upper rooftop
    pbf_move_left_joystick(context, {0, +1}, 500ms, 1200ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_move_left_joystick(context, {0, +1}, 500ms, 1200ms);

    //  Roll to the right, next to the Kirlia rooftop
    ssf_press_left_joystick(context, {+0.5, 0}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Climb onto the Kirlia rooftop
    pbf_move_left_joystick(context, {0, -1}, 500ms, 1200ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Roll right towards the bulkhead
    ssf_press_left_joystick(context, {+0.5, 0}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Adjust the camera angle back to the original angle
    pbf_move_left_joystick(context, {-0.357, +0.5}, 80ms, 160ms);
    pbf_press_button(context, BUTTON_L, 80ms, 160ms);

    //  Climb onto the next rooftop
    ssf_press_left_joystick(context, {+0.5, 0}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Roll towards the Munna rooftop
    pbf_move_left_joystick(context, {+1, 0}, 500ms, 1200ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Climb onto the Munna rooftop and roll
    pbf_move_left_joystick(context, {+1, 0}, 500ms, 1200ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    //  Roll back towards the ladder
    ssf_press_left_joystick(context, {0, +0.5}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    context.wait_for_all_requests();
    //  The route back to the ladder also counts as a spawn attempt
    stats.spawns++;
    env.update_stats();
}

//  Route back up to Latias to trigger a potential shiny sound
void hunt_latias_check(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats)
{
    //  Snap to the ladder by moving and watching for the A button prompt
    ButtonWatcher ButtonA(
        COLOR_RED,
        ButtonType::ButtonA,
        {0.4, 0.1, 0.2, 0.8},
        &env.console.overlay(),
        Milliseconds(100)
    );
    const int ret = run_until<ProControllerContext>(
        env.console, context,
        [&](ProControllerContext& context){
            pbf_move_left_joystick(context, {+0.5, +1}, 5000ms, 0ms);
        },
        {{ButtonA}}
    );
    if (ret < 0){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::SEND_ERROR_REPORT,
            "hunt_latias_check(): Cannot detect ladder after 5 seconds",
            env.console
        );
    }else{
        env.console.log_info("Detected ladder.");
    }

    //  Run to Latias to trigger a potential shiny sound
    env.log_info("Move to check Latias.");
    env.log_to_ui("To Check Latias");
    pbf_press_button(context, BUTTON_A, 160ms, 80ms);
    ssf_press_left_joystick(context, {0, +1}, 0ms, 4000ms, 0ms);
    pbf_mash_button(context, BUTTON_Y, 4000ms);
    context.wait_for_all_requests();
}


//  We save at warp pad and spawn Latios only once per game reset
void hunt_latios(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& MIN_CALORIE_TO_CATCH)
{
    detect_interactable(env.console, context);
    //  Warp to rooftop to see Latios
    pbf_press_button(context, BUTTON_A, 160ms, 80ms);
    context.wait_for_all_requests();
    detect_interactable(env.console, context);

    stats.spawns++;
    env.update_stats();
    //  Roll to Latios to trigger potential shiny sound


    pbf_press_button(context, BUTTON_Y, 100ms, 900ms);
    pbf_wait(context, 500ms); //  wait for falling down
    pbf_press_button(context, BUTTON_Y, 100ms, 900ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 900ms);
    pbf_wait(context, 500ms);
    context.wait_for_all_requests();
}


void hunt_cobalion(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& MIN_CALORIE_TO_CATCH)
{
    while(true){
        //  run to the right to spawn in Cobalion
        ssf_press_button(context, BUTTON_B, 0ms, 6000ms, 0ms);
        pbf_move_left_joystick(context, {+1, 0}, 7000ms, 0ms);
        pbf_wait(context, 100ms);
        //  run to the left to despawn
        //  add 20ms to try to ensure drift never prevents despawning
        ssf_press_button(context, BUTTON_B, 0ms, 6000ms, 0ms);
        pbf_move_left_joystick(context, {-1, 0}, 7020ms, 0ms);
        pbf_wait(context, 100ms);

        context.wait_for_all_requests();

        stats.spawns++;
        env.update_stats();
        //  Spawn refreshing loop takes 14 sec. Going to check Cobalion takes 13 sec.
        //  10 for 10 cal per sec
        const uint16_t min_calorie = MIN_CALORIE_TO_CATCH + (14 + 13) * 10;

        if (check_calorie(env.console, context, min_calorie)){
            break;
        }
    }

    //  Run to Cobalion to trigger potential shiny sound
    env.log_info("Move to check Cobalion.");
    env.log_to_ui("To Check Cobalion");

    //  run right to line up with Cobalion
    ssf_press_button(context, BUTTON_B, 0ms, 6000ms, 0ms);
    pbf_move_left_joystick(context, {+1, 0}, 8200ms, 0ms);
    context.wait_for_all_requests();
    stats.spawns++;
    env.update_stats();
    //  run forward to trigger potential shiny sound
    pbf_wait(context, 100ms);
    ssf_press_button(context, BUTTON_B, 0ms, 3000ms, 0ms);
    pbf_move_left_joystick(context, {0, +1}, 4800ms, 0ms);
    pbf_wait(context, 500ms);

    context.wait_for_all_requests();
}

//  Use teleport pad to refresh Terrakion spawns until MIN_CALORIE is reached.
// Then move close to Terrakion so the shiny sound detector (from the caller level)
//  can detect shiny and stop program.
//  This function always returns false to mean it will not require the program to
//  stop, as it relies on the shiny sound detector from the caller level.
void hunt_terrakion(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& MIN_CALORIE_TO_CATCH)
{
    while(true){
        //  Warp away from Terrakion to despawn
        detect_interactable(env.console, context);
        pbf_press_button(context, BUTTON_A, 160ms, 80ms);
        context.wait_for_all_requests();

        //  Warp towards Terrakion
        detect_interactable(env.console, context);
        pbf_press_button(context, BUTTON_A, 160ms, 80ms);
        context.wait_for_all_requests();

        //  Roll and roll back on Terrakion's roof to respawn
        detect_interactable(env.console, context);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
        pbf_move_left_joystick(context, {0, -1}, 80ms, 160ms);
        pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

        context.wait_for_all_requests();

        stats.spawns++;
        env.update_stats();

        //  Spawn refreshing loop takes 3 sec. Going to check Virizion takes 8 sec.
        //  10 for 10 cal per sec
        if (check_calorie(env.console, context, MIN_CALORIE_TO_CATCH, (3 + 8) * 10)){
            break;
        }
    }

    //  Use warp pads to reset position
    detect_interactable(env.console, context);
    pbf_press_button(context, BUTTON_A, 160ms, 80ms);
    context.wait_for_all_requests();

    detect_interactable(env.console, context);
    pbf_press_button(context, BUTTON_A, 160ms, 80ms);
    context.wait_for_all_requests();
    detect_interactable(env.console, context);

    //  Roll to Terrakion to trigger potential shiny sound
    env.log_info("Move to check Terrakion.");
    env.log_to_ui("To Check Terrakion");

    ssf_press_left_joystick(context, {-0.15, +0.5}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    stats.spawns++;
    env.update_stats();

    ssf_press_left_joystick(context, {0, +0.5}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    ssf_press_left_joystick(context, {+0.45, +0.5}, 0ms, 500ms, 0ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);
    pbf_press_button(context, BUTTON_Y, 100ms, 1000ms);

    context.wait_for_all_requests();
}

#if 0
//  TODO: WIP: use OpenCV to traverse the alley to move to check
//  Virizion.
void hunt_virizion_balcony(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& MIN_CALORIE_TO_CATCH)
{

    std::string model_path = "PokemonLZA/YOLO/Virizion.onnx";
    YOLOWatcher yolo_watcher(env.console.overlay(), model_path);

    const uint16_t min_calorie = MIN_CALORIE_TO_CATCH;

    //  running forward
    const Milliseconds run_duration(4400);

    while(true){
        //  running forward
        ssf_press_button(context, BUTTON_B, 0ms, 2*run_duration, 0ms);
        //  Add 30 ms to avoid any drift using the balustrade
        pbf_move_left_joystick(context, {0, +1}, run_duration + 30ms, 0ms);
        //  run back
        pbf_move_left_joystick(context, {0, -1}, run_duration, 0ms);
        //  Wait for a short time to allow the game to register the next button B press
        pbf_wait(context, 100ms);
        context.wait_for_all_requests();

        stats.spawns++;
        env.update_stats();

        if (check_calorie(env.console, context, min_calorie)){
            break;
        }
    }

    env.log_info("Move to check Virizion");
    env.log_to_ui("To Check Virizion");
    //  We have done enough shuttle runs to refresh Virizion spawns.
    //  Now run towards it to check shiny!

    //  Push left joystick rightward to let the character face right
    pbf_move_left_joystick(context, {+1, 0}, 100ms, 0ms);
    //  Roll once to leave the balcony area
    pbf_press_button(context, BUTTON_Y, 100ms, 1s);
    context.wait_for_all_requests();

    size_t trash_bin_idx = yolo_watcher.label_index("trash-bin");

    run_until<ProControllerContext>(
        env.console, context,
        [&](ProControllerContext& context){
            //  Run downstairs towards the trash bin
            ssf_press_button(context, BUTTON_B, 0ms, Seconds(1), 0ms);
            pbf_move_left_joystick(context, {0, +1}, Seconds(5), 0ms);
            context.wait_for_all_requests();

            while(true){
                const std::vector<DetectionBox>& detections = yolo_watcher.detected_boxes();
                const DetectionBox* detection = find_detection(detections, trash_bin_idx);
                if (detection == nullptr){
                    context.wait_for(100ms);
                    continue;
                }

                double center_x = detection->box.x + detection->box.width/2;

                env.log_info("Found trash bin");
                env.log_to_ui(std::format("Found Trash Bin at {:.2f}", center_x));
                if (0.45 <= center_x && center_x <= 0.55){
                    //  We are facing the trash bin, stop
                    env.log_to_ui("Facing Trash Bin");
                    break;
                }
                double dir_x = (center_x < 0.5 ? -0.5 : 0.5);
                int duration = static_cast<int>(std::fabs(center_x - 0.5) * 1000);
                pbf_move_right_joystick(context, {dir_x, 0.0}, Milliseconds(duration), 0ms);
                context.wait_for_all_requests();
            }
        },
        {{yolo_watcher}}
    );
}
#endif


//  Use shuttle run on rooftop to refresh Virizion spawns until MIN_CALORIE is reached.
// Then move close to Virizion so the shiny sound detector (from the caller level)
//  can detect shiny and stop program
void hunt_virizion_rooftop(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats,
    SimpleIntegerOption<uint16_t>& MIN_CALORIE_TO_CATCH,
    bool& use_switch1_only_timings
)
{
    auto climb_ladder = [&](Milliseconds hold){
        pbf_move_left_joystick(context, {0.0, 1.0}, hold, 0ms);
    };
    auto run_forward = [&](Milliseconds hold){
        pbf_controller_state(context, BUTTON_B, DPAD_NONE, {0.0, 1.0}, {0.0, 0.0}, hold);
    };
    auto run_backward = [&](Milliseconds hold){
        pbf_controller_state(context, BUTTON_B, DPAD_NONE, {0.0, -1.0}, {0.0, 0.0}, hold);
    };
    auto change_character_facing_direction = [&](double left_joystick_x, double left_joystick_y){
        pbf_move_left_joystick(context, {left_joystick_x, left_joystick_y}, 500ms, 0ms);
    };
    auto run_changing_direction = [&](Milliseconds hold, double right_joystick_x){
        ssf_press_button(context, BUTTON_B, 0ms, hold, 0ms);
        ssf_press_left_joystick(context, {0, +1}, 0ms, hold, 0ms);
        ssf_press_right_joystick(context, {right_joystick_x, 0}, 0ms, hold, 0ms);
        ssf_mash1_button(context, BUTTON_A, hold);
    };
    auto rotom_glide = [&](Milliseconds hold){
        ssf_press_left_joystick(context, {0, +1}, 0ms, hold, 0ms);
        ssf_mash1_button(context, BUTTON_A, hold);
    };

    //  Starting facing the ladder
    //  This loop takes about 15 sec
    while(true){
        pbf_press_button(context, BUTTON_A, 100ms, 500ms); //  hop on ladder
        climb_ladder(2800ms);
        run_forward(2500ms);
        run_backward(use_switch1_only_timings ? 3050ms : 3000ms);
        pbf_wait(context, use_switch1_only_timings ? 1100ms : 1s); //  wait for drop to lower level
        run_backward(2000ms);
        run_forward(2500ms);
        context.wait_for_all_requests();
        stats.spawns++;
        env.update_stats();
        //  Spawn refreshing loop takes 15 sec. Going to check Virizion takes 22 sec.
        //  10 for 10 cal per sec
        if (check_calorie(env.console, context, MIN_CALORIE_TO_CATCH, (15 + 22) * 10)){
            break;
        }
    }

    //  This movement to Virizion takes about 22 sec
    pbf_press_button(context, BUTTON_A, 100ms, 500ms);
    climb_ladder(2800ms);
    run_forward(2500ms);
    change_character_facing_direction(0.0, -1.0); //  face backwards
    //  align camera to face what character is facing
    pbf_press_button(context, BUTTON_L, 200ms, 800ms);

    context.wait_for_all_requests();
    env.log_info("Move to check Virizion");
    env.log_to_ui("To Check Virizion");

    run_forward(use_switch1_only_timings ? 2700ms : 2600ms);
    pbf_wait(context, use_switch1_only_timings ? 1100ms : 1s); //  wait for drop to lower level
    run_changing_direction(3000ms, -0.15);
    rotom_glide(use_switch1_only_timings ? 2600ms : 2500ms);
    stats.spawns++;
    env.update_stats();
    run_forward(5s);
    context.wait_for_all_requests();
}


} //  namespace

void ShinyHunt_HyperspaceLegendary::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    assert_16_9_720p_min(env.logger(), env.console);
    HyperspaceCalorieDetector::warm_ocr();

    //  Connect the controller.
    require_player(env.console, context, BUTTON_B);

    ShinyHunt_HyperspaceLegendary_Descriptor::Stats& stats = env.current_stats<ShinyHunt_HyperspaceLegendary_Descriptor::Stats>();

    uint8_t shiny_count = 0;
    float shiny_coefficient = 1.0;
    PokemonLA::ShinySoundDetector shiny_detector(env.console, [&](float error_coefficient) -> bool {
        //  Warning: This callback will be run from a different thread than this function.
        shiny_count++;
        stats.shinies++;
        env.update_stats();
        env.console.overlay().add_log("Shiny Sound Detected!", COLOR_YELLOW);
        shiny_coefficient = error_coefficient;
        return true;
    });

    bool use_switch1_only_timings = false;
    //  VIRIZION hunting requires different timings between Switch 1 and 2
    if (LEGENDARY == Legendary::VIRIZION){
        //  check whether this is Switch 1 or 2.
        ConsoleType console_type = env.console.state().console_type();
        if (console_type == ConsoleType::Unknown){
            env.log_to_ui("Detecting Console Type");
            env.console.log_info("Unknown Switch type. Try to detect.");
            console_type = detect_console_type_from_in_game(env.console, context);
        }
        use_switch1_only_timings = is_switch1(console_type);
    }

    while (true){
        if (LEGENDARY == Legendary::LATIAS_ALT){
            if (hunt_latias_alt(env, context, stats, LATIAS_VISUAL_SHINY_THRESHOLD)){
                //  shiny found
                SHINY_DETECTED.on_shiny_sighted(
                    env, env.console, context,
                    shiny_count
                );
                break;
            }
        }else{
            if (LEGENDARY == Legendary::LATIAS){
                hunt_latias_route(env, context, stats, MIN_CALORIE_TO_CATCH);
            }
            const int ret = run_until<ProControllerContext>(
                env.console, context,
                [&](ProControllerContext& context){
                    if (LEGENDARY == Legendary::LATIAS){
                        hunt_latias_check(env, context, stats);
                    }else if (LEGENDARY == Legendary::LATIOS){
                        hunt_latios(env, context, stats, MIN_CALORIE_TO_CATCH);
                    }else if (LEGENDARY == Legendary::VIRIZION){
                        hunt_virizion_rooftop(env, context, stats, MIN_CALORIE_TO_CATCH, use_switch1_only_timings);
                    }else if (LEGENDARY == Legendary::TERRAKION){
                        hunt_terrakion(env, context, stats, MIN_CALORIE_TO_CATCH);
                    }else if (LEGENDARY == Legendary::COBALION){
                        hunt_cobalion(env, context, stats, MIN_CALORIE_TO_CATCH);
                    }else{
                        OperationFailedExceptionWithScreenshot::fire(
                            ErrorReportMode::SEND_ERROR_REPORT,
                            "legendary hunt not implemented",
                            env.console
                        );
                    }
                },
                { {shiny_detector} }
            );

            shiny_detector.throw_if_no_sound();
            shiny_detector.clear();

            if (ret == 0 && SHINY_DETECTED.on_shiny_sound(
                env, env.console, context,
                shiny_count,
                shiny_coefficient
            )){
                break;
            }
        }

        //  no shiny sound detected or no shiny legendary detected. Reset game
        go_home(env.console, context);
        reset_game_from_home(env, env.console, context);
        stats.game_resets++;
        env.update_stats();
        if (stats.game_resets % 10 == 0){
            send_program_status_notification(env, NOTIFICATION_STATUS);
        }
    } //  end while (true)

    go_home(env.console, context);
    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}


}   //  namespace PokemonLZA
}   //  namespace NintendoSwitch
}   //  namespace PokemonAutomation
