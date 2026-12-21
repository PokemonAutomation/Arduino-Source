/*  BDSP Eye Blink Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP_EyeCapture.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Returned when the frame cannot be matched at all.
//  Callers read a high score as "eye open",
//  so a frame we can't measure never gets counted as a blink.
const double NO_MATCH = 1.0;


EyeBlinkDetector::EyeBlinkDetector(const ImageViewRGB32& open_eye, ImageFloatBox search_box)
    : m_search_box(search_box)
{
    if (!open_eye){
        throw InternalProgramError(
            nullptr, PA_CURRENT_FUNCTION,
            "EyeBlinkDetector: No eye template was supplied."
        );
    }

    cv::cvtColor(to_OpenCV_ref(open_eye), m_template, cv::COLOR_BGRA2GRAY);

    cv::Scalar mean;
    cv::Scalar stddev;
    cv::meanStdDev(m_template, mean, stddev);
    if (stddev[0] <= 0){
        //  A flat template correlates with everything equally and can never see a blink
        throw InternalProgramError(
            nullptr, PA_CURRENT_FUNCTION,
            "EyeBlinkDetector: The eye template is a single flat colour."
        );
    }
}

double EyeBlinkDetector::match(const ImageViewRGB32& frame, ImageFloatBox* location) const{
    if (!frame || frame.height() == 0){
        return NO_MATCH;
    }

    ImageViewRGB32 region = extract_box_reference(frame, m_search_box);
    if (!region){
        return NO_MATCH;
    }

    //  Rescale the region to the resolution the template was cropped at based on the capture height
    ImageRGB32 rescaled;
    if (frame.height() != BDSP_TEMPLATE_REFERENCE_HEIGHT){
        double scale = (double)BDSP_TEMPLATE_REFERENCE_HEIGHT / (double)frame.height();
        size_t width = (size_t)std::llround(region.width() * scale);
        size_t height = (size_t)std::llround(region.height() * scale);
        if (width == 0 || height == 0){
            return NO_MATCH;
        }
        rescaled = region.scale_to(width, height);
        region = rescaled;
    }

    if (region.width() < template_width() || region.height() < template_height()){
        return NO_MATCH;
    }

    //  Match the greyscale image to the template by zero-normalized cross correlation
    cv::Mat grey;
    cv::cvtColor(to_OpenCV_ref(region), grey, cv::COLOR_BGRA2GRAY);

    cv::Mat scores;
    cv::matchTemplate(grey, m_template, scores, cv::TM_CCOEFF_NORMED);

    double best = NO_MATCH;
    cv::Point where;
    cv::minMaxLoc(scores, nullptr, &best, nullptr, &where);

    //  The eye rarely sits on a whole pixel.
    //  A parabola through the peak and its neighbours, per axis,
    //  recovers the height and position between pixels.
    const double peak = best;
    double dx = 0;
    double dy = 0;
    auto refine = [&](float before, float after, double& offset){
        double at = peak;
        double curvature = (double)before - 2 * at + (double)after;
        if (curvature >= 0){
            return;     //  not a peak along this axis
        }
        offset = 0.5 * ((double)before - (double)after) / curvature;
        best -= ((double)before - (double)after) * ((double)before - (double)after) / (8 * curvature);
    };
    if (where.x > 0 && where.x + 1 < scores.cols){
        refine(scores.at<float>(where.y, where.x - 1), scores.at<float>(where.y, where.x + 1), dx);
    }
    if (where.y > 0 && where.y + 1 < scores.rows){
        refine(scores.at<float>(where.y - 1, where.x), scores.at<float>(where.y + 1, where.x), dy);
    }
    best = std::min(best, 1.0);

    if (location != nullptr){
        double region_width = (double)region.width();
        double region_height = (double)region.height();
        *location = ImageFloatBox(
            m_search_box.x + m_search_box.width * (where.x + dx) / region_width,
            m_search_box.y + m_search_box.height * (where.y + dy) / region_height,
            m_search_box.width * (double)template_width() / region_width,
            m_search_box.height * (double)template_height() / region_height
        );
    }
    return best;
}





EyeBlinkWatcher::EyeBlinkWatcher(
    std::string label,
    const ImageViewRGB32& open_eye,
    ImageFloatBox search_box,
    VideoOverlay& overlay,
    Color color
)
    : VisualInferenceCallback(label)
    , m_label(label)
    , m_detector(open_eye, search_box)
    , m_overlay(overlay)
    , m_tracking_a(color, search_box, label)
    , m_tracking_b(color, search_box, label)
    , m_tracking_shown(nullptr)
    , m_last_tracking_update(WallClock::min())
    , m_last_match(1.0)
{}

EyeBlinkWatcher::~EyeBlinkWatcher(){
    if (m_tracking_shown != nullptr){
        m_overlay.remove_box(*m_tracking_shown);
    }
}

void EyeBlinkWatcher::make_overlays(VideoOverlaySet&) const{
    //  The tracking box is drawn directly, as it moves; the search box is not drawn.
}

void EyeBlinkWatcher::move_tracking_box(const ImageFloatBox& location, WallClock timestamp){
    WriteSpinLock lg(m_tracking_lock, PA_CURRENT_FUNCTION);
    //  The overlay is redrawn for every box change, so the tracking box moves at most every 50ms.
    if (m_tracking_shown != nullptr && timestamp - m_last_tracking_update < std::chrono::milliseconds(50)){
        return;
    }
    OverlayBox* next = m_tracking_shown == &m_tracking_a ? &m_tracking_b : &m_tracking_a;
    next->box = location;
    m_overlay.add_box(*next);
    if (m_tracking_shown != nullptr){
        m_overlay.remove_box(*m_tracking_shown);
    }
    m_tracking_shown = next;
    m_last_tracking_update = timestamp;
}

void EyeBlinkWatcher::hide_tracking_box(){
    WriteSpinLock lg(m_tracking_lock, PA_CURRENT_FUNCTION);
    if (m_tracking_shown != nullptr){
        m_overlay.remove_box(*m_tracking_shown);
        m_tracking_shown = nullptr;
    }
}

bool EyeBlinkWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    //  Score each frame once, even if it is handed over again.
    if (timestamp == m_last_frame){
        return false;
    }
    m_last_frame = timestamp;

    if (!m_crop_folder.empty()){
        ImageRGB32 crop = crop_at_reference_scale(frame, m_detector.search_box());
        if (crop){
            long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                timestamp.time_since_epoch()
            ).count();
            crop.save(m_crop_folder + std::to_string(ms) + ".png");
        }
    }
    ImageFloatBox location;
    bool located = false;
    {
        location.width = -1;
        double value = m_detector.match(frame, &location);
        located = location.width >= 0;
        WriteSpinLock lg(m_lock, PA_CURRENT_FUNCTION);
        m_samples.emplace_back(BlinkMatchSample{timestamp, value});
        m_last_match = value;
    }
    if (located){
        move_tracking_box(location, timestamp);
    }
    //  Never stops the session
    return false;
}

std::vector<BlinkMatchSample> EyeBlinkWatcher::samples() const{
    ReadSpinLock lg(m_lock, PA_CURRENT_FUNCTION);
    return m_samples;
}
size_t EyeBlinkWatcher::sample_count() const{
    ReadSpinLock lg(m_lock, PA_CURRENT_FUNCTION);
    return m_samples.size();
}
double EyeBlinkWatcher::last_match() const{
    ReadSpinLock lg(m_lock, PA_CURRENT_FUNCTION);
    return m_last_match;
}

void EyeBlinkWatcher::discard_before(WallClock keep_from){
    WriteSpinLock lg(m_lock, PA_CURRENT_FUNCTION);
    auto keep = std::lower_bound(
        m_samples.begin(), m_samples.end(), keep_from,
        [](const BlinkMatchSample& sample, WallClock cutoff){
            return sample.timestamp < cutoff;
        }
    );
    if (keep == m_samples.begin()){
        return;
    }
    m_samples.erase(m_samples.begin(), keep);
}

void EyeBlinkWatcher::add_earlier_samples(const std::vector<BlinkMatchSample>& earlier){
    WriteSpinLock lg(m_lock, PA_CURRENT_FUNCTION);
    std::vector<BlinkMatchSample> merged;
    merged.reserve(earlier.size() + m_samples.size());
    for (const BlinkMatchSample& sample : earlier){
        if (!m_samples.empty() && sample.timestamp >= m_samples[0].timestamp){
            break;
        }
        merged.emplace_back(sample);
    }
    merged.insert(merged.end(), m_samples.begin(), m_samples.end());
    m_samples = std::move(merged);
}




}
}
}
