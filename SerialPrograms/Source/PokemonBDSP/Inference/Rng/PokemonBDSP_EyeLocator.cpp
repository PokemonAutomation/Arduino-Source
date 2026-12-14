/*  BDSP Eye Locator
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Color.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "PokemonBDSP_EyeCapture.h"
#include "PokemonBDSP_EyeLocator.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


static cv::Mat grey_of(const ImageViewRGB32& image){
    cv::Mat grey;
    if (image){
        cv::cvtColor(to_OpenCV_ref(image), grey, cv::COLOR_BGRA2GRAY);
    }
    return grey;
}

static bool is_flat(const cv::Mat& grey){
    cv::Scalar mean;
    cv::Scalar stddev;
    cv::meanStdDev(grey, mean, stddev);
    return stddev[0] <= 0;
}

static double same_size_ncc(const cv::Mat& a, const cv::Mat& b){
    cv::Mat scores;
    cv::matchTemplate(a, b, scores, cv::TM_CCOEFF_NORMED);
    double best = -1;
    cv::minMaxLoc(scores, nullptr, &best);
    return best;
}

//  cv::Rect's own union treats an empty rect as a point at the origin.
static cv::Rect unite(const cv::Rect& a, const cv::Rect& b){
    if (a.area() <= 0){
        return b;
    }
    if (b.area() <= 0){
        return a;
    }
    int x0 = std::min(a.x, b.x);
    int y0 = std::min(a.y, b.y);
    int x1 = std::max(a.x + a.width, b.x + b.width);
    int y1 = std::max(a.y + a.height, b.y + b.height);
    return cv::Rect(x0, y0, x1 - x0, y1 - y0);
}



EyeLocator::EyeLocator(EyeLocateConfig config)
    : m_config(std::move(config))
{}


void EyeLocator::add_reference(const ImageViewRGB32& crop){
    cv::Mat grey = grey_of(crop);
    if (grey.empty() || is_flat(grey)){
        return;
    }
    if (!m_reference_frames.empty() && grey.size() != m_reference_frames[0].size()){
        return;
    }
    m_reference_frames.emplace_back(std::move(grey));
}


bool EyeLocator::finish_reference(std::string& failure_reason){
    const size_t count = m_reference_frames.size();
    if (count < 10){
        failure_reason = "only " + std::to_string(count) + " usable frames came back from "
            "the box. Check that video is arriving and the box is not on a flat colour.";
        return false;
    }

    //  Get the frame most like all the others
    size_t best = 0;
    double best_score = -2;
    std::vector<double> scores;
    for (size_t a = 0; a < count; a++){
        scores.clear();
        for (size_t b = 0; b < count; b++){
            if (a != b){
                scores.emplace_back(same_size_ncc(m_reference_frames[a], m_reference_frames[b]));
            }
        }
        std::nth_element(scores.begin(), scores.begin() + scores.size() / 2, scores.end());
        double score = scores[scores.size() / 2];
        if (score > best_score){
            best_score = score;
            best = a;
        }
    }
    m_reference = m_reference_frames[best].clone();

    int width = m_reference.cols;
    int height = m_reference.rows;
    int inset_x = (int)std::lround(width * m_config.core_inset);
    int inset_y = (int)std::lround(height * m_config.core_inset);
    int core_width = width - 2 * inset_x;
    int core_height = height - 2 * inset_y;
    if (core_width < 8 || core_height < 8){
        failure_reason = "the box is too small. Draw it around the character's whole head.";
        return false;
    }
    m_inset = cv::Point(inset_x, inset_y);
    m_core_template = m_reference(cv::Rect(inset_x, inset_y, core_width, core_height)).clone();
    if (is_flat(m_core_template)){
        failure_reason = "the middle of the box is a flat colour. Draw it around the "
            "character's head.";
        return false;
    }

    std::vector<cv::Mat> cores;
    cores.reserve(count);
    for (const cv::Mat& frame : m_reference_frames){
        cv::Mat core = align(frame);
        if (!core.empty()){
            cores.emplace_back(std::move(core));
        }
    }
    m_reference_frames.clear();
    m_reference_frames.shrink_to_fit();
    if (cores.size() < 10){
        failure_reason = "the scene inside the box kept changing (" + std::to_string(cores.size())
            + " of " + std::to_string(count) + " frames lined up). The character needs to "
            "be standing still.";
        return false;
    }

    //  Per pixel: the open-eyed value, and how much it wobbles from noise and leftover sway.
    m_median = cv::Mat(core_height, core_width, CV_8U);
    m_threshold = cv::Mat(core_height, core_width, CV_32F);
    std::vector<uint8_t> values(cores.size());
    std::vector<int> deviations(cores.size());
    const size_t middle = cores.size() / 2;
    for (int y = 0; y < core_height; y++){
        for (int x = 0; x < core_width; x++){
            for (size_t c = 0; c < cores.size(); c++){
                values[c] = cores[c].at<uint8_t>(y, x);
            }
            std::nth_element(values.begin(), values.begin() + middle, values.end());
            int median = values[middle];
            for (size_t c = 0; c < cores.size(); c++){
                deviations[c] = abs((int)values[c] - median);
            }
            std::nth_element(deviations.begin(), deviations.begin() + middle, deviations.end());
            //  The median deviation times 1.4826 estimates the standard deviation.
            double sigma = std::max(1.4826 * deviations[middle], 2.0);
            m_median.at<uint8_t>(y, x) = (uint8_t)median;
            m_threshold.at<float>(y, x) = (float)std::max(
                m_config.minimum_difference, m_config.noise_sigmas * sigma
            );
        }
    }

    std::vector<float> thresholds(m_threshold.begin<float>(), m_threshold.end<float>());
    std::nth_element(thresholds.begin(), thresholds.begin() + thresholds.size() / 2, thresholds.end());
    m_threshold_median = thresholds[thresholds.size() / 2];
    return true;
}


cv::Mat EyeLocator::align(const cv::Mat& grey) const{
    if (grey.empty() || grey.size() != m_reference.size()){
        return cv::Mat();
    }
    cv::Mat scores;
    cv::matchTemplate(grey, m_core_template, scores, cv::TM_CCOEFF_NORMED);
    double best = -1;
    cv::Point where;
    cv::minMaxLoc(scores, nullptr, &best, nullptr, &where);
    //  Written this way round so a NaN score is rejected too.
    if (!(best >= m_config.minimum_alignment)){
        return cv::Mat();
    }

    //  Refine the peak to a fraction of a pixel and shift by that.
    auto vertex = [](float before, float at, float after){
        float curvature = before - 2 * at + after;
        return curvature == 0 ? 0.0 : 0.5 * (double)(before - after) / (double)curvature;
    };
    double dx = 0;
    double dy = 0;
    if (where.x > 0 && where.x + 1 < scores.cols){
        dx = vertex(
            scores.at<float>(where.y, where.x - 1),
            scores.at<float>(where.y, where.x),
            scores.at<float>(where.y, where.x + 1)
        );
    }
    if (where.y > 0 && where.y + 1 < scores.rows){
        dy = vertex(
            scores.at<float>(where.y - 1, where.x),
            scores.at<float>(where.y, where.x),
            scores.at<float>(where.y + 1, where.x)
        );
    }
    //  Cut out the template-sized patch at the refined match position (x, y)
    //  by shifting the image left by x and up by y using a 2x3 affine matrix
    //  [1 0 -x; 0 1 -y]
    cv::Matx23d shift(1, 0, -(where.x + dx), 0, 1, -(where.y + dy));
    cv::Mat aligned;
    cv::warpAffine(
        grey, aligned, shift, m_core_template.size(),
        cv::INTER_LINEAR, cv::BORDER_REPLICATE
    );
    return aligned;
}


bool EyeLocator::add_frame(const ImageViewRGB32& crop, WallClock timestamp){
    if (m_located){
        return true;
    }
    if (m_median.empty()){
        return false;
    }

    if (m_event_open && timestamp - m_event_last > m_config.event_gap){
        close_event();
        if (m_located){
            return true;
        }
    }

    cv::Mat core = align(grey_of(crop));
    if (core.empty()){
        m_frames_skipped++;
        return false;
    }
    m_frames_used++;

    cv::Mat difference;
    cv::absdiff(core, m_median, difference);
    difference.convertTo(difference, CV_32F);
    cv::Mat mask = difference > m_threshold;
    cv::morphologyEx(
        mask, mask, cv::MORPH_OPEN,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(2, 2))
    );

    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    int components = cv::connectedComponentsWithStats(mask, labels, stats, centroids, 8, CV_32S);

    cv::Rect changed;
    size_t changed_area = 0;
    for (int c = 1; c < components; c++){
        int area = stats.at<int>(c, cv::CC_STAT_AREA);
        if ((size_t)area < m_config.minimum_component_area){
            continue;
        }
        cv::Rect component(
            stats.at<int>(c, cv::CC_STAT_LEFT),
            stats.at<int>(c, cv::CC_STAT_TOP),
            stats.at<int>(c, cv::CC_STAT_WIDTH),
            stats.at<int>(c, cv::CC_STAT_HEIGHT)
        );
        //  Where sway correction falls short, not an eye.
        if (component.x == 0 || component.y == 0
            || component.x + component.width == core.cols
            || component.y + component.height == core.rows
        ){
            m_border_specks++;
            continue;
        }
        changed = unite(changed, component);
        changed_area += (size_t)area;
    }
    if (changed_area == 0){
        return false;
    }
    m_largest_change = std::max(m_largest_change, changed_area);

    if (!m_event_open){
        m_event_open = true;
        m_event_valid = true;
        m_event_start = timestamp;
        m_event_rect = cv::Rect();
    }
    m_event_last = timestamp;
    m_event_rect = unite(m_event_rect, changed);

    double core_area = (double)core.cols * (double)core.rows;
    if ((double)changed_area > m_config.maximum_changed_fraction * core_area){
        //  Too much changed at once for a blink.
        m_event_valid = false;
    }
    return false;
}


void EyeLocator::close_event(){
    m_event_open = false;
    if (!m_event_valid){
        return;
    }
    m_events_seen++;
    if (m_event_last - m_event_start > m_config.maximum_event_duration){
        m_events_too_long++;
        return;
    }
    if (std::min(m_event_rect.width, m_event_rect.height) < m_config.minimum_event_side){
        m_events_too_thin++;
        return;
    }
    add_event(m_event_rect);
}


void EyeLocator::add_event(const cv::Rect& rect){
    Place* place = nullptr;
    for (Place& existing : m_clusters){
        double smaller = (double)std::min(existing.rect.area(), rect.area());
        double overlap = (double)(existing.rect & rect).area();
        if (smaller > 0 && overlap >= m_config.agreement_overlap * smaller){
            existing.rect = unite(existing.rect, rect);
            existing.blinks++;
            place = &existing;
            break;
        }
    }
    if (place == nullptr){
        m_clusters.emplace_back(Place{rect, 1});
        place = &m_clusters.back();
    }
    if (place->blinks < m_config.required_blinks){
        return;
    }

    //  Pad, keep inside the centre, then move to reference-crop coordinates.
    int pad = m_config.padding;
    int x0 = std::max(0, place->rect.x - pad);
    int y0 = std::max(0, place->rect.y - pad);
    int x1 = std::min(m_median.cols, place->rect.x + place->rect.width + pad);
    int y1 = std::min(m_median.rows, place->rect.y + place->rect.height + pad);
    m_blink = cv::Rect(x0 + m_inset.x, y0 + m_inset.y, x1 - x0, y1 - y0);

    //  Grow to the template size around the same centre, shifted back inside the crop.
    auto grow = [&](int start, int length, int limit){
        int target = std::max(length, m_config.minimum_template_side);
        target = std::min(target, std::max(length, limit - 2 * m_config.minimum_slide));
        int from = start + length / 2 - target / 2;
        from = std::max(0, std::min(from, limit - target));
        return std::make_pair(from, target);
    };
    std::pair<int, int> gx = grow(m_blink.x, m_blink.width, m_reference.cols);
    std::pair<int, int> gy = grow(m_blink.y, m_blink.height, m_reference.rows);
    m_eye = cv::Rect(gx.first, gy.first, gx.second, gy.second);
    m_located = true;
}


size_t EyeLocator::best_place_blinks() const{
    size_t best = 0;
    for (const Place& place : m_clusters){
        best = std::max(best, place.blinks);
    }
    return best;
}



static double seconds_since(WallClock start){
    return std::chrono::duration_cast<std::chrono::duration<double>>(
        current_time() - start
    ).count();
}

static std::string describe_not_located(const EyeLocator& locator, const EyeLocateConfig& config){
    return "no blink repeated in the same place within "
        + std::to_string(config.timeout.count()) + "s. Saw "
        + std::to_string(locator.events_seen()) + " brief change(s), "
        + std::to_string(locator.events_too_long()) + " of them too long to be a blink; "
        "the most in one place was " + std::to_string(locator.best_place_blinks())
        + ". Frames used " + std::to_string(locator.frames_used()) + ", skipped "
        + std::to_string(locator.frames_skipped())
        + ". Change threshold median " + tostr_fixed(locator.threshold_median(), 1)
        + " grey levels; largest change " + std::to_string(locator.largest_change())
        + " px; " + std::to_string(locator.events_too_thin()) + " too thin; "
        + std::to_string(locator.border_specks()) + " edge specks skipped"
        + ". Check the box is around the character's head and the character is "
        "standing still.";
}


std::vector<EyeLocateResult> locate_eyes(
    Logger& logger,
    VideoFeed& video,
    CancellableScope& scope,
    const std::vector<BdspEyeTemplate>& eyes,
    const EyeLocateConfig& config
){
    const size_t count = eyes.size();
    std::vector<EyeLocateResult> results(count);
    std::vector<EyeLocator> locators;
    locators.reserve(count);
    for (size_t e = 0; e < count; e++){
        locators.emplace_back(config);
    }
    //  Still being watched: not failed, and not yet located.
    std::vector<bool> active(count, true);
    WallClock start = current_time();

    auto fail = [&](size_t e, std::string reason){
        active[e] = false;
        results[e].seconds = seconds_since(start);
        results[e].failure_reason = std::move(reason);
        logger.log(
            "Could not locate " + eyes[e].label + "'s eye: " + results[e].failure_reason,
            COLOR_RED
        );
    };

    //  Developer aid: keep every crop so a failure can be replayed offline.
    auto dump = [&](size_t e, const char* phase, const ImageRGB32& crop){
        if (config.dump_folder.empty() || !crop){
            return;
        }
        long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            current_time() - start
        ).count();
        crop.save(
            config.dump_folder + eyes[e].label + "/" + phase + "-"
            + std::to_string(ms) + ".png"
        );
    };

    //  Reference phase: every eye from the same frames.
    WallClock reference_end = start + config.reference_time;
    while (current_time() < reference_end){
        scope.wait_for(config.frame_period);
        VideoSnapshot shot = video.snapshot();
        if (!shot){
            continue;
        }
        for (size_t e = 0; e < count; e++){
            ImageRGB32 crop = crop_at_reference_scale(shot, eyes[e].search_box);
            dump(e, "ref", crop);
            locators[e].add_reference(crop);
        }
    }
    std::string watching;
    for (size_t e = 0; e < count; e++){
        std::string reason;
        if (!locators[e].finish_reference(reason)){
            fail(e, std::move(reason));
            continue;
        }
        watching += (watching.empty() ? "" : ", ") + eyes[e].label + " (change threshold "
            + tostr_fixed(locators[e].threshold_median(), 1) + ")";
    }

    //  Detection phase: stops as soon as every remaining eye is found.
    auto any_active = [&]{
        for (bool a : active){
            if (a){
                return true;
            }
        }
        return false;
    };
    if (any_active()){
        logger.log("Watching for " + watching + " to blink twice, to find each eye inside its box.");
    }
    WallClock deadline = current_time() + config.timeout;
    while (any_active() && current_time() < deadline){
        scope.wait_for(config.frame_period);
        VideoSnapshot shot = video.snapshot();
        if (!shot){
            continue;
        }
        for (size_t e = 0; e < count; e++){
            if (!active[e]){
                continue;
            }
            ImageRGB32 crop = crop_at_reference_scale(shot, eyes[e].search_box);
            dump(e, "det", crop);
            if (locators[e].add_frame(crop, shot.timestamp)){
                active[e] = false;
                results[e].seconds = seconds_since(start);
            }
        }
    }

    //  Turn each locator into a result.
    for (size_t e = 0; e < count; e++){
        EyeLocateResult& result = results[e];
        if (!result.failure_reason.empty()){
            continue;   //  failed in the reference phase, already logged
        }
        const EyeLocator& locator = locators[e];
        if (!locator.located()){
            fail(e, describe_not_located(locator, config));
            continue;
        }

        const cv::Rect& blink = locator.blink_rect();
        const cv::Rect& eye = locator.eye_rect();
        if (blink.width < config.minimum_eye_side || blink.height < config.minimum_eye_side){
            fail(e,
                "the eye found is only " + std::to_string(blink.width) + "x"
                + std::to_string(blink.height) + " pixels at 1080p, too small to match reliably."
            );
            continue;
        }

        const ImageFloatBox& search_box = eyes[e].search_box;
        cv::Size size = locator.crop_size();
        result.eye_box = ImageFloatBox(
            search_box.x + search_box.width * eye.x / size.width,
            search_box.y + search_box.height * eye.y / size.height,
            search_box.width * eye.width / size.width,
            search_box.height * eye.height / size.height
        );
        result.blinks = locator.best_place_blinks();
        result.success = true;

        logger.log(
            "Located " + eyes[e].label + "'s eye: blinks over " + std::to_string(blink.width)
            + "x" + std::to_string(blink.height) + " px, template " + std::to_string(eye.width)
            + "x" + std::to_string(eye.height) + " px at 1080p, box {"
            + tostr_fixed(result.eye_box.x, 4) + ", " + tostr_fixed(result.eye_box.y, 4) + ", "
            + tostr_fixed(result.eye_box.width, 4) + ", " + tostr_fixed(result.eye_box.height, 4)
            + "}, from " + std::to_string(result.blinks) + " blinks in "
            + tostr_fixed(result.seconds, 1) + "s (" + std::to_string(locator.events_seen())
            + " brief changes, " + std::to_string(locator.places_seen()) + " places).",
            COLOR_BLUE
        );
    }
    return results;
}


}
}
}
