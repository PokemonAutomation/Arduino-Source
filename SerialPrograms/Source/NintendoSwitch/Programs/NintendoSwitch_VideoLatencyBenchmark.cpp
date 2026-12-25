/*  Video Latency Benchmark
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <optional>
#include <string>
#include <vector>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/ImageTools/ImageDiff.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch_VideoLatencyBenchmark.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


VideoLatencyBenchmark_Descriptor::VideoLatencyBenchmark_Descriptor()
    : SingleSwitchProgramDescriptor(
        "NintendoSwitch:VideoLatencyBenchmark",
        "Nintendo Switch", "Video Latency Benchmark",
        "Programs/NintendoSwitch/VideoLatencyBenchmark.html",
        "Measure the time from a button press to the first video frame that shows it. "
        "Start in a game where X opens a menu and B closes it.",
        PanelQualityStanding::DEVELOPER,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

VideoLatencyBenchmark::VideoLatencyBenchmark()
    : ITERATIONS(
        "<b>Iterations:</b><br>Number of open/close cycles to measure.",
        LockMode::LOCK_WHILE_RUNNING,
        20, 1, 1000
    )
{
    PA_ADD_OPTION(ITERATIONS);
}


namespace{

//  Time for the game to finish the animation of the previous press.
constexpr Milliseconds SETTLE_TIME = 1500ms;
//  How long to watch the still screen before a press.
constexpr Milliseconds NOISE_WINDOW = 500ms;
//  Give up on a press if the screen has not changed by then.
constexpr Milliseconds RESPONSE_TIMEOUT = 3000ms;
constexpr Milliseconds HOLD_TIME = 80ms;
//  A frame counts as changed when its pixel_RMSD() from the still screen
//  exceeds the still screen's own largest deviation by this factor and margin.
constexpr double NOISE_MULTIPLIER = 2.0;
constexpr double NOISE_MARGIN = 5.0;


struct Sample{
    double latency_ms;
    //  A frame went missing while waiting, so the change may have come up to
    //  one frame earlier than measured.
    bool frame_gap;
};

struct StillScreen{
    VideoSnapshot reference;
    //  Largest pixel_RMSD() of any frame in the window from "reference".
    double noise;
    double frame_period_ms;
};


double milliseconds(WallClock::duration duration){
    return std::chrono::duration<double, std::milli>(duration).count();
}

bool same_size(const ImageRGB32& a, const ImageRGB32& b){
    return a.width() == b.width() && a.height() == b.height();
}

double percentile(std::vector<double> values, double p){
    std::sort(values.begin(), values.end());
    return values[(size_t)(p * (double)(values.size() - 1) + 0.5)];
}

//  Wait for the first frame newer than "after". Returns a null snapshot if
//  none arrives by "deadline".
VideoSnapshot next_frame(
    VideoFeed& feed, CancellableScope& scope,
    WallClock after, WallClock deadline
){
    while (current_time() < deadline){
        VideoSnapshot snapshot = feed.snapshot_latest_blocking();
        if (snapshot && snapshot.timestamp > after){
            return snapshot;
        }
        scope.wait_for(1ms);
    }
    return VideoSnapshot();
}

//  Returns nothing if the video stalls or changes size during the window.
std::optional<StillScreen> watch_still_screen(VideoFeed& feed, CancellableScope& scope){
    StillScreen ret;
    ret.reference = next_frame(feed, scope, current_time(), current_time() + RESPONSE_TIMEOUT);
    if (!ret.reference){
        return std::nullopt;
    }
    ret.noise = 0;
    std::vector<double> periods;
    WallClock last = ret.reference.timestamp;
    const WallClock end = current_time() + NOISE_WINDOW;
    while (true){
        VideoSnapshot frame = next_frame(feed, scope, last, end);
        if (!frame){
            break;
        }
        if (!same_size(*ret.reference.frame, *frame.frame)){
            return std::nullopt;
        }
        ret.noise = std::max(ret.noise, ImageMatch::pixel_RMSD(*ret.reference.frame, *frame.frame));
        periods.emplace_back(milliseconds(frame.timestamp - last));
        last = frame.timestamp;
    }
    if (periods.empty()){
        return std::nullopt;
    }
    ret.frame_period_ms = percentile(std::move(periods), 0.5);
    return ret;
}

std::string summarize(const std::string& label, const std::vector<Sample>& samples){
    if (samples.empty()){
        return label + ": n = 0";
    }
    std::vector<double> values;
    size_t gaps = 0;
    for (const Sample& sample : samples){
        values.emplace_back(sample.latency_ms);
        if (sample.frame_gap){
            gaps++;
        }
    }
    return label + ": n = " + std::to_string(values.size()) +
        ", min = " + tostr_fixed(percentile(values, 0), 1) + " ms" +
        ", p50 = " + tostr_fixed(percentile(values, 0.5), 1) + " ms" +
        ", p90 = " + tostr_fixed(percentile(values, 0.9), 1) + " ms" +
        ", max = " + tostr_fixed(percentile(values, 1), 1) + " ms" +
        ", samples with a frame gap (included) = " + std::to_string(gaps);
}

}


void VideoLatencyBenchmark::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    VideoFeed& feed = env.console.video();
    const uint16_t iterations = ITERATIONS;

    const VideoBackendOption& backend_option = GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BACKEND0;
    const EnumEntry* backend = backend_option.database().find(backend_option.current_value());
    const std::string backend_name = backend == nullptr ? "unknown" : backend->slug;

    //  A frame from the last second, so frozen video is caught here.
    VideoSnapshot first = next_frame(feed, context, current_time() - 1000ms, current_time() + RESPONSE_TIMEOUT);
    if (!first){
        throw UserSetupError(env.logger(), "No video detected.");
    }
    env.log(
        "Video Latency Benchmark: backend = " + backend_name +
        ", resolution = " + std::to_string(first->width()) + "x" + std::to_string(first->height()) +
        ", source fps = " + tostr_fixed(feed.fps_source(), 1)
    );

    std::vector<Sample> open_samples;
    std::vector<Sample> close_samples;

    auto report = [&]{
        std::vector<Sample> all_samples = open_samples;
        all_samples.insert(all_samples.end(), close_samples.begin(), close_samples.end());
        env.log("Video Latency Benchmark (" + backend_name + ")");
        env.log(summarize("Open (X)", open_samples));
        env.log(summarize("Close (B)", close_samples));
        const std::string all = summarize("All", all_samples);
        env.log(all);
        env.console.overlay().add_log(all);
    };

    //  Returns an error message, or nothing on success.
    auto measure = [&](Button button, std::vector<Sample>& samples) -> std::optional<std::string>{
        context.wait_for_all_requests();
        context.wait_for(SETTLE_TIME);

        std::optional<StillScreen> still = watch_still_screen(feed, context);
        if (!still){
            return "The video stalled or changed size before the press.";
        }
        const double threshold = still->noise * NOISE_MULTIPLIER + NOISE_MARGIN;

        //  The queue is idle, so the press goes out as soon as it is issued.
        const WallClock pressed = current_time();
        pbf_press_button(context, button, HOLD_TIME, 0ms);

        WallClock last = pressed;
        bool frame_gap = false;
        const WallClock deadline = pressed + RESPONSE_TIMEOUT;
        while (true){
            VideoSnapshot frame = next_frame(feed, context, last, deadline);
            if (!frame){
                return "No change detected after the press. Noise = " + tostr_fixed(still->noise, 1);
            }
            if (!same_size(*still->reference.frame, *frame.frame)){
                return "The video changed size after the press.";
            }
            if (last != pressed && milliseconds(frame.timestamp - last) > 1.5 * still->frame_period_ms){
                frame_gap = true;
            }
            last = frame.timestamp;
            const double rmsd = ImageMatch::pixel_RMSD(*still->reference.frame, *frame.frame);
            if (rmsd > threshold){
                const double latency_ms = milliseconds(frame.timestamp - pressed);
                samples.emplace_back(Sample{latency_ms, frame_gap});
                env.log(
                    "Latency = " + tostr_fixed(latency_ms, 1) + " ms, rmsd = " + tostr_fixed(rmsd, 1) +
                    ", threshold = " + tostr_fixed(threshold, 1) +
                    ", frame period = " + tostr_fixed(still->frame_period_ms, 1) + " ms" +
                    (frame_gap ? ", frame gap" : "")
                );
                return std::nullopt;
            }
        }
    };

    for (uint16_t c = 0; c < iterations; c++){
        //  After a failed press the menu state is unknown, so stop rather than
        //  pair the next press with the wrong screen.
        for (auto [button, samples] : {
            std::pair<Button, std::vector<Sample>*>{BUTTON_X, &open_samples},
            std::pair<Button, std::vector<Sample>*>{BUTTON_B, &close_samples},
        }){
            std::optional<std::string> error = measure(button, *samples);
            if (error){
                report();
                throw_and_log<OperationFailedException>(
                    env.console, ErrorReportMode::NO_ERROR_REPORT,
                    *error
                );
            }
        }
        env.console.overlay().add_log("Cycle " + std::to_string(c + 1) + "/" + std::to_string(iterations));
    }
    context.wait_for_all_requests();
    report();
}



}
}
