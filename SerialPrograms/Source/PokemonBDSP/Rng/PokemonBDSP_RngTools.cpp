/*  BDSP RNG Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <cmath>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Notification.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP/Inference/ShinyDetection/PokemonBDSP_ShinyEncounterDetector.h"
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


bool start_blink_watchers(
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


//  How many times the eyes are found and watched before giving up on a blink threshold.
const size_t FIND_EYES_TRIES = 3;

BlinkRecovery recover_state_or_find_eyes_again(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::vector<BdspEyeTemplate>& setups,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    BlinkRecoveryConfig config
){
    for (size_t attempt = 1;; attempt++){
        //  The last try gets the full time.
        config.give_up_if_noisy = attempt < FIND_EYES_TRIES;
        BlinkRecovery recovery = recover_state_from_blinks(
            env, context, watchers, callbacks, display, config
        );
        if (recovery.success || !recovery.no_threshold || attempt >= FIND_EYES_TRIES){
            return recovery;
        }
        env.log("Could not read the blinks: " + recovery.failure_reason
            + ". Finding the eyes again (try " + std::to_string(attempt + 1) + " of "
            + std::to_string(FIND_EYES_TRIES) + ").", COLOR_ORANGE);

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

void open_registered_items(ProControllerContext& context){
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_press_button(context, BUTTON_PLUS, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
    pbf_move_left_joystick(context, {0, +1}, 100ms, 100ms);
}

bool open_player_blinks(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box
){
    BlinkSceneConfig scene = dialog_blink_scene(5);
    //  B first, in case the menu came up without its dialogue box.
    scene.retry_press = [](ProControllerContext& context){
        pbf_mash_button(context, BUTTON_B, 1s);
        open_registered_items(context);
    };
    ShortDialogDetector dialog;
    for (size_t attempt = 0; attempt < 2; attempt++){
        open_registered_items(context);
        if (!wait_for_blink_scene(env, context, player_eye(eye_box), scene, "Overworld blinks")){
            return false;
        }
        //  The box takes two B presses to close. The first press is made now for a quicker close later
        pbf_press_button(context, BUTTON_B, 80ms, 600ms);
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && dialog.detect(frame)){
            return true;
        }
        env.log("The dialogue box closed on the first B press. Opening it again.", COLOR_ORANGE);
    }
    return false;
}


bool start_eye_watcher(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& eye_box,
    const std::function<ImageFloatBox()>& draw_box,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    std::string& failure_reason,
    const std::vector<BdspEyeTemplate>& other_eyes
){
    //  Open the box, unless one is already up.
    ShortDialogDetector dialog;
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame || !dialog.detect(frame)){
        if (!open_player_blinks(env, context, eye_box)){
            failure_reason = "the dialogue box from Plus never came up with the player holding still";
            return false;
        }
    }
    std::vector<BdspEyeTemplate> setups = player_eye(draw_box ? draw_box() : eye_box);
    setups.insert(setups.end(), other_eyes.begin(), other_eyes.end());
    return watch_eyes(env, context, setups, watchers, callbacks, failure_reason);
}


void log_rng_state(Logger& logger, const BlinkRecovery& recovery){
    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
    logger.log("RNG state: " + recovery.state.to_string(), COLOR_BLUE);
    logger.log("PokeFinder seeds: " + tostr_hex_padded(16, seed0)
        + " " + tostr_hex_padded(16, seed1), COLOR_BLUE);
    logger.log("Found from " + std::to_string(recovery.events) + " rolls. Timing with a tick of "
        + tostr_default(recovery.clock.tick_seconds) + "s.", COLOR_BLUE);
    logger.log("Anchored on advance " + std::to_string(recovery.clock.anchor_advance)
        + "; now at advance " + std::to_string(recovery.clock.advance_at(current_time()))
        + ".", COLOR_BLUE);
}


void number_from_tick_start(BlinkRecovery& recovery, uint8_t player_slot){
    uint8_t humanoids = recovery.clock.humanoids;
    uint64_t shift = (humanoids - player_slot % humanoids) % humanoids;
    if (shift == 0){
        return;
    }
    Xorshift128 rng(recovery.state);
    rng.advance(shift);
    recovery.state = rng.state();
    recovery.clock.anchor_advance -= shift;
}



BattleShinyCheck check_battle_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool wild, std::chrono::seconds timeout, bool use_sound,
    EventNotificationOption& error_notification,
    EventNotificationOption& shiny_notification,
    const std::string& title,
    std::vector<std::pair<std::string, std::string>> details,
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
    send_program_notification(
        env, shiny_notification,
        COLOR_STAR_SHINY, title,
        std::move(details),
        "", result.get_best_screenshot()
    );
    if (take_video){
        pbf_wait(context, 5000ms);
        pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 5000ms);
        context.wait_for_all_requests();
    }
    return check;
}


void log_landing(Logger& logger, uint64_t target_advance, uint64_t landed_advance){
    if (landed_advance == target_advance){
        logger.log("Landed on advance " + std::to_string(target_advance) + ", as aimed.",
            COLOR_BLUE);
        return;
    }
    bool late = landed_advance > target_advance;
    uint64_t off = late ? landed_advance - target_advance : target_advance - landed_advance;
    logger.log(
        "Landed on advance " + std::to_string(landed_advance) + " instead of "
        + std::to_string(target_advance) + " — " + (late ? "late by " : "early by ")
        + std::to_string(off) + " advance(s).",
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
    logger.log(
        std::to_string(m_offsets.size()) + " measured attempt(s) landed "
        + tostr_fixed(mean, 2) + " advance(s) off on average, so the correction moves by "
        + std::to_string(shift) + " to " + std::to_string(m_value) + ". Set \"Advances "
        "Correction\" to " + std::to_string(m_value) + " to start from it next time.",
        COLOR_BLUE
    );
    m_offsets.clear();
    return true;
}


}
}
}
