/*  BDSP Intro Seed Finder
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <chrono>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Async/InferenceSession.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP/Rng/PokemonBDSP_StateSolver.h"
#include "PokemonBDSP_IntroSeedFinder.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{
    using namespace Pokemon;


const double TOLERANCE_SECONDS = 0.10;

//  Where Munchlax's eye sits in the intro.
const BdspEyeTemplate MUNCHLAX_EYE{
    "Munchlax",
    {0.3880, 0.6398, 0.0104, 0.0296},
    {0.3828, 0.6306, 0.0208, 0.0481},
};


IntroSeedFinder_Descriptor::IntroSeedFinder_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:IntroSeedFinder",
        STRING_POKEMON + " BDSP", "Intro Seed Finder",
        "Programs/PokemonBDSP/IntroSeedFinder.html",
        "Recover the RNG seed from the intro cutscene by watching Munchlax blink, so that the "
        "secret ID can be worked out from the trainer card afterwards.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


IntroSeedFinder::IntroSeedFinder()
    : GO_HOME_WHEN_DONE(false)
{
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);
}


//  some gaps are too near a bucket boundary to be read (roughly a third at the default tolerance)
static size_t count_usable(const std::vector<double>& intervals, double tolerance){
    size_t usable = 0;
    for (double gap : intervals){
        uint32_t bucket = 0;
        double margin = 0;
        if (bdsp_pokemon_blink_bucket_with_margin(gap, bucket, margin) && margin >= tolerance){
            usable++;
        }
    }
    return usable;
}

static std::vector<double> intervals_of(const std::vector<Blink>& blinks){
    std::vector<double> intervals;
    if (blinks.size() < 2){
        return intervals;
    }
    intervals.reserve(blinks.size() - 1);
    for (size_t c = 1; c < blinks.size(); c++){
        intervals.emplace_back(blinks[c].seconds - blinks[c - 1].seconds);
    }
    return intervals;
}


void IntroSeedFinder::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    STATE_DISPLAY.reset();
    COLLECTION_DISPLAY.reset();

    double fps = env.console.video().fps_source();
    if (0 < fps && fps < 25){
        env.log_warning("Capture is at " + tostr_default(fps) + " fps, which may be too slow to time the blinks.");
    }

    BdspEyeTemplate munchlax = MUNCHLAX_EYE;

    env.log_info("Recording Munchlax's open eye.");
    EyeCaptureResult captured = record_eye_templates(
        env.logger(), env.console.video(), static_cast<CancellableScope&>(context), {munchlax}
    );
    if (!captured.success){
        throw UserSetupError(env.logger(),
            "Could not record Munchlax's eye: " + captured.failure_reason
            + " Start the program with Munchlax on screen."
        );
    }
    EyeBlinkWatcher watcher(
        munchlax.label, captured.eyes[0], munchlax.search_box, env.console.overlay(), COLOR_CYAN
    );
    std::vector<PeriodicInferenceCallback> callbacks;
    callbacks.emplace_back(watcher, 16ms);

    //  Held across the whole run
    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    size_t expected = recommended_pokemon_blink_count(TOLERANCE_SECONDS);
    env.log_info("Watching Munchlax blink.");

    //  how many blinks are needed comes down to luck
    WallClock deadline = current_time() + 1500s;
    //  Move the camera now and then, so the Switch does not dim.
    WallClock next_nudge = current_time() + 180s;

    bool have_candidate = false;
    Xorshift128State candidate;
    size_t candidate_blinks = 0;
    double threshold = -1;  //  set once, as soon as enough blinks have been seen

    PokemonBlinkSolveResult confirmed;
    size_t confirmed_blinks = 0;
    size_t blink_count = 0;
    while (true){
        if (current_time() >= deadline){
            throw UserSetupError(env.logger(),
                "No seed confirmed after 1500 seconds. Check the overlay box is on Munchlax's eye."
            );
        }

        subcontext.wait_until(std::min(deadline, current_time() + 1s));

        if (current_time() >= next_nudge){
            pbf_move_right_joystick(context, {1.0, 0.0}, 80ms, 0ms);
            context.wait_for_all_requests();
            next_nudge = current_time() + 180s;
        }

        std::vector<BlinkMatchSample> samples = watcher.samples();
        if (samples.empty()){
            continue;
        }
        if (threshold <= 0){
            threshold = blink_threshold(samples);
            if (threshold <= 0){
                COLLECTION_DISPLAY.set_note("Determining blink threshold...");
                continue;
            }
            env.log_debug("Blink threshold: " + tostr_fixed(threshold, 3) + ".");
        }
        std::vector<Blink> blinks = extract_blinks(samples, threshold);
        //  No need to go further until another blink is recorded
        if (blinks.size() == blink_count){
            continue;
        }
        blink_count = blinks.size();

        std::vector<double> intervals = intervals_of(blinks);
        size_t usable = count_usable(intervals, TOLERANCE_SECONDS);

        COLLECTION_DISPLAY.set_progress(blinks.size(), expected);
        env.log_debug(std::to_string(blinks.size()) + " blinks, " + std::to_string(usable) + " usable.");

        //  Each usable gap pins four bits, so 128 bits needs 32 of them.
        if (usable < 32){
            continue;
        }
        //  A candidate is confirmed by 6 more blinks.
        if (have_candidate && blinks.size() < candidate_blinks + 6){
            continue;
        }

        PokemonBlinkSolveRequest request;
        request.intervals = intervals;
        request.tolerance_seconds = TOLERANCE_SECONDS;
        PokemonBlinkSolveResult result = solve_state_from_pokemon_blinks(request, nullptr);
        if (!result.success){
            continue;
        }

        if (have_candidate && result.state == candidate){
            confirmed = result;
            confirmed_blinks = blinks.size();
            break;
        }
        if (have_candidate){
            //  Two different answers means at least one came from a bad reading
            env.log_warning("The provisional state changed. Confirming again.");
        }else{
            env.log_info("Provisional state " + result.state.to_string() + ". Confirming.");
        }
        have_candidate = true;
        candidate = result.state;
        candidate_blinks = blinks.size();
    }

    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    xorshift128_state_to_seed_pair(confirmed.state, seed0, seed1);

    env.log_info("Seed confirmed. State: " + confirmed.state.to_string() + " (PokeFinder seeds "
        + tostr_hex_padded(16, seed0) + " " + tostr_hex_padded(16, seed1) + ").", COLOR_BLUE);

    STATE_DISPLAY.set_state(confirmed.state, confirmed_blinks);
    COLLECTION_DISPLAY.set_progress(confirmed_blinks, confirmed_blinks);

    GO_HOME_WHEN_DONE.run_end_of_program(context);
}




}
}
}
