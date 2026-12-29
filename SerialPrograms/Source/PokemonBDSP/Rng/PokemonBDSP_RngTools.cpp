/*  BDSP RNG Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_Superscalar.h"
#include "Pokemon/Pokemon_Notification.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP/Inference/ShinyDetection/PokemonBDSP_ShinyEncounterDetector.h"
#include "PokemonBDSP/Programs/PokemonBDSP_BasicCatcher.h"
#include "PokemonBDSP/Programs/PokemonBDSP_EncounterHandler.h"
#include "PokemonBDSP_RngCalibration.h"
#include "PokemonBDSP_RngTools.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


BlinkSceneConfig dialog_blink_scene(size_t press_retries, Button retry_button){
    std::shared_ptr<ShortDialogDetector> dialog = std::make_shared<ShortDialogDetector>();
    BlinkSceneConfig scene;
    scene.frame_filter = [dialog](const ImageViewRGB32& frame){ return dialog->detect(frame); };
    scene.press_retries = press_retries;
    scene.retry_button = retry_button;
    return scene;
}


bool watch_eyes(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
){
    if (!locate_scene_eyes(env, context, setups, failure_reason)){
        return false;
    }
    EyeCaptureResult captured = record_eye_templates(
        env.logger(), env.console.video(), static_cast<CancellableScope&>(context), setups
    );
    if (!captured.success){
        failure_reason = captured.failure_reason;
        return false;
    }
    make_blink_watchers(env.console.overlay(), setups, captured.eyes, watchers, callbacks);
    return true;
}


bool wait_and_watch_eyes(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<BdspEyeTemplate> setups,
    const BlinkSceneConfig& scene, const std::string& scene_name,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason
){
    if (!wait_for_blink_scene(env, context, setups, scene, scene_name)){
        failure_reason = "never reached the " + scene_name + " position";
        return false;
    }
    return watch_eyes(env, context, setups, watchers, callbacks, failure_reason);
}


BlinkRecovery recover_state_or_find_eyes_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    BlinkRecoveryConfig config
){
    //  How many times the eyes are found and watched before giving up on a blink threshold.
    const size_t tries = 3;
    for (size_t attempt = 1;; attempt++){
        //  The last try gets the full time.
        config.give_up_if_noisy = attempt < tries;
        BlinkRecovery recovery = recover_state_from_blinks(
            env, context, watchers, callbacks, display, config
        );
        if (recovery.success || !recovery.no_threshold || attempt >= tries){
            return recovery;
        }
        env.log_warning("Could not read the blinks. Finding the eyes again.");

        //  The callbacks point to the watchers.
        callbacks.clear();
        watchers.clear();
        std::vector<BdspEyeTemplate> found = setups;
        std::string failure;
        if (!watch_eyes(env, context, found, watchers, callbacks, failure)){
            recovery.failure_reason += "; then " + failure;
            return recovery;
        }
    }
}


std::vector<BdspEyeTemplate> player_eye(const ImageFloatBox& eye_box){
    return {BdspEyeTemplate{"Player", eye_box, eye_box, 0}};
}

//  In the overworld, open the registered item menu: Plus, then up.
//  Each time it opens, the RNG advances once more.
static void open_registered_items(ProControllerContext& context){
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
}

bool draw_steady_eye_box(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::function<ImageFloatBox()>& draw_box,
    const BlinkSceneConfig& scene, const std::string& scene_name,
    ImageFloatBox& eye_box
){
    for (size_t tries = 0; tries < 3; tries++){
        if (tries > 0){
            env.log_warning("Nothing held still in the eye box. Draw it again.");
        }
        eye_box = draw_box();
        if (wait_for_blink_scene(env, context, player_eye(eye_box), scene, scene_name)){
            return true;
        }
    }
    return false;
}

//  open_player_blinks(), waiting for "eyes" to hold still.
//  With no eyes, this only waits for the dialogue box.
static bool open_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& eyes,
    double minimum_steadiness
){
    BlinkSceneConfig scene = dialog_blink_scene(5);
    scene.minimum_steadiness = minimum_steadiness;
    //  B first, in case the menu came up without its dialogue box.
    scene.retry_press = [](ProControllerContext& context){
        pbf_mash_button(context, BUTTON_B, 1s);
        open_registered_items(context);
    };
    ShortDialogDetector dialog;
    for (size_t attempt = 0; attempt < 2; attempt++){
        open_registered_items(context);
        if (!wait_for_blink_scene(env, context, eyes, scene, "Overworld blinks")){
            return false;
        }
        //  The box takes two B presses to close.
        //  The first press is made now, so it closes quicker later.
        pbf_press_button(context, BUTTON_B, 80ms, 600ms);
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && dialog.detect(frame)){
            return true;
        }
        env.log_warning("The dialogue box closed on the first B press. Opening it again.");
    }
    return false;
}

bool open_player_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    double minimum_steadiness
){
    return open_blinks(env, context, player_eye(eye_box), minimum_steadiness);
}

void close_menu_and_talk(ProControllerContext& context, DpadPosition toward_pokemon){
    //  Hold toward the Pokemon until after the A press, so no idle animation starts in between.
    //  This only walks into the Pokemon.
    //  Presses are only sent once something comes after them, so the whole sequence is queued at once.
    //  An A press while the box is still up would only close it, so A comes 800ms after B.
    ssf_press_dpad(context, toward_pokemon, 200ms, 1500ms, 0ms);
    ssf_press_button(context, BUTTON_B, 800ms, 80ms, 0ms);
    ssf_press_button(context, BUTTON_A, 0ms, 80ms, 0ms);
    pbf_wait(context, 500ms);
}


bool start_eye_watcher(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    const std::function<ImageFloatBox()>& draw_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason,
    const std::vector<BdspEyeTemplate>& other_eyes,
    double minimum_steadiness
){
    //  Open the dialogue box, unless one is already up.
    //  If the eye box is about to be drawn, don't wait for the player to hold still in the old one.
    ShortDialogDetector dialog;
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame || !dialog.detect(frame)){
        std::vector<BdspEyeTemplate> eyes;
        if (!draw_box){
            eyes = player_eye(eye_box);
        }
        if (!open_blinks(env, context, eyes, minimum_steadiness)){
            failure_reason = "the dialogue box from Plus never came up with the player holding still";
            return false;
        }
    }
    ImageFloatBox box = eye_box;
    if (draw_box){
        BlinkSceneConfig scene = dialog_blink_scene(2);
        scene.minimum_steadiness = minimum_steadiness;
        //  Another press could close the dialogue box.
        scene.retry_press = [](ProControllerContext&){};
        if (!draw_steady_eye_box(env, context, draw_box, scene, "Drawn eye box", box)){
            failure_reason = "nothing held still in the eye box that was drawn";
            return false;
        }
    }
    std::vector<BdspEyeTemplate> setups = player_eye(box);
    setups.insert(setups.end(), other_eyes.begin(), other_eyes.end());
    return watch_eyes(env, context, setups, watchers, callbacks, failure_reason);
}


bool return_to_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    double minimum_steadiness
){
    if (!open_player_blinks(env, context, eye_box, minimum_steadiness)){
        return false;
    }
    WallClock now = current_time();
    for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        watcher->discard_before(now);
    }
    return true;
}


bool open_menu_from_blinks(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    pbf_press_button(context, BUTTON_B, 80ms, 150ms);
    pbf_press_button(context, BUTTON_X, 160ms, 0ms);
    context.wait_for_all_requests();
    MenuWatcher menu;
    if (wait_until(env.console, context, 3s, {{menu}}) == 0){
        context.wait_for(100ms);
        return true;
    }
    //  The menu did not come up. Close whatever is open and try again
    env.log_warning("The menu did not open right after closing the dialogue box. Trying again.");
    pbf_mash_button(context, BUTTON_B, 1s);
    if (!close_overworld_dialog(env.console, context)){
        return false;
    }
    return open_menu(env.console, context);
}


void log_rng_state(Logger& logger, const BlinkRecovery& recovery){
    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
    logger.info("RNG state: " + recovery.state.to_string() + " (PokeFinder seeds "
        + tostr_hex_padded(16, seed0) + " " + tostr_hex_padded(16, seed1) + "), now at advance "
        + std::to_string(recovery.clock.advance_at(current_time())) + ".", COLOR_BLUE);
}



BattleShinyCheck check_battle_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool wild, std::chrono::seconds timeout, bool use_sound,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& target,
    bool take_video
){
    DoublesShinyDetection wild_result;
    ShinyDetectionResult own_result;
    detect_shiny_battle(
        env, env.console, context,
        wild_result, own_result,
        error_notification,
        wild ? WILD_POKEMON : YOUR_POKEMON,
        timeout,
        use_sound
    );
    const ShinyDetectionResult& result = wild
        ? static_cast<const ShinyDetectionResult&>(wild_result)
        : own_result;

    BattleShinyCheck check;
    check.known = result.shiny_type != ShinyType::UNKNOWN;
    check.shiny = is_likely_shiny(result.shiny_type);
    if (!check.shiny){
        return check;
    }
    send_shiny_notification(
        env, shiny_notification, title, std::move(fields), target, result.get_best_screenshot()
    );
    if (take_video){
        PokemonBDSP::take_video(context);
        context.wait_for_all_requests();
    }
    return check;
}


void send_shiny_notification(
    SingleSwitchProgramEnvironment& env, EventNotificationOption& notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& target, const ImageViewRGB32& image
){
    bool unexpected = target.shiny_known && target.pokemon.shiny == BdspShiny::None;
    fields.emplace_back(unexpected ? "Target" : "Details", target.to_string("\n"));
    if (unexpected){
        fields.emplace_back("Note", "The target was not shiny, so this " + STRING_POKEMON + " is not the target.");
    }
    send_program_notification(
        env, notification, COLOR_STAR_SHINY, title,
        std::move(fields),
        "", image, true
    );
}


void send_hit_notification(
    SingleSwitchProgramEnvironment& env, EventNotificationOption& notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> fields,
    const BdspPokemonDetails& made
){
    fields.emplace_back("Details", made.to_string("\n"));
    VideoSnapshot screen = env.console.video().snapshot();
    send_program_notification(
        env, notification, COLOR_GREEN, title,
        std::move(fields),
        "", screen ? (ImageViewRGB32)screen : ImageViewRGB32()
    );
}


bool catch_wild(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    Language language, const std::string& ball_slug, std::string& failure_reason
){
    CatchResults results = basic_catcher(env.console, context, language, ball_slug, 999);
    switch (results.result){
    case CatchResult::POKEMON_CAUGHT:
        return true;
    case CatchResult::POKEMON_FAINTED:
        failure_reason = "the wild " + STRING_POKEMON + " fainted";
        return false;
    case CatchResult::OWN_FAINTED:
        failure_reason = "the lead fainted";
        return false;
    case CatchResult::OUT_OF_BALLS:
        failure_reason = "out of balls";
        return false;
    case CatchResult::BALL_LIMIT_REACHED:
        failure_reason = "the ball limit was reached";
        return false;
    case CatchResult::CANNOT_THROW_BALL:
        failure_reason = "a ball could not be thrown";
        return false;
    case CatchResult::TIMED_OUT:
        failure_reason = "catching timed out";
        return false;
    }
    failure_reason = "the catch failed";
    return false;
}



void log_target(
    Logger& logger, const std::string& label, uint64_t target_advance, const BdspPokemonDetails& target
){
    logger.info(label + " advance " + std::to_string(target_advance) + ": " + target.to_string()
        + (target.log_note.empty() ? "" : " (" + target.log_note + ")") + ".", COLOR_BLUE);
}

void log_advance_offset(Logger& logger, uint64_t target_advance, uint64_t actual_advance){
    if (actual_advance == target_advance){
        logger.info("Got advance " + std::to_string(actual_advance) + ", as aimed.", COLOR_BLUE);
        return;
    }
    bool late = actual_advance > target_advance;
    uint64_t off = late ? actual_advance - target_advance : target_advance - actual_advance;
    logger.info(
        "Got advance " + std::to_string(actual_advance) + ", aimed for " + std::to_string(target_advance)
        + " (" + std::to_string(off) + (late ? " late)." : " early)."),
        COLOR_ORANGE
    );
}



AdvancesCorrection::AdvancesCorrection(size_t minimum_samples, double threshold)
    : m_minimum_samples(minimum_samples)
    , m_threshold(threshold)
{}

void AdvancesCorrection::reset(int64_t value){
    m_value = value;
    m_offsets.clear();
}

bool AdvancesCorrection::record(Logger& logger, int64_t offset, uint8_t humanoids, bool enabled){
    //  Keep only the part within a tick, from -(ticks/2 - 1) to ticks/2.
    if (humanoids > 1){
        int64_t ticks = humanoids;
        offset = ((offset % ticks) + ticks) % ticks;
        if (offset > ticks / 2){
            offset -= ticks;
        }
    }
    m_offsets.emplace_back(offset);
    if (!enabled || m_offsets.size() < m_minimum_samples){
        return false;
    }
    double mean = 0;
    for (int64_t o : m_offsets){
        mean += (double)o;
    }
    mean /= (double)m_offsets.size();
    if (std::abs(mean) < m_threshold){
        return false;
    }
    int64_t shift = (int64_t)std::llround(mean);
    if (shift == 0){
        return false;
    }
    m_value += shift;
    logger.info(
        "The last " + std::to_string(m_offsets.size()) + " attempts were " + tostr_fixed(mean, 2)
        + " advance(s) off on average. Correction is now " + std::to_string(m_value) + ".",
        COLOR_BLUE
    );
    m_offsets.clear();
    return true;
}


}
}
}
