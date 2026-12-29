/*  BDSP Eye Capture
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Color.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "PokemonBDSP_EyeCapture.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


ImageRGB32 crop_at_reference_scale(const ImageViewRGB32& frame, const ImageFloatBox& box){
    if (!frame || frame.height() == 0){
        return ImageRGB32();
    }
    ImageViewRGB32 region = extract_box_reference(frame, box);
    if (!region){
        return ImageRGB32();
    }
    if (frame.height() == BDSP_TEMPLATE_REFERENCE_HEIGHT){
        return region.copy();
    }
    double scale = (double)BDSP_TEMPLATE_REFERENCE_HEIGHT / (double)frame.height();
    size_t width = (size_t)std::llround(region.width() * scale);
    size_t height = (size_t)std::llround(region.height() * scale);
    if (width == 0 || height == 0){
        return ImageRGB32();
    }
    return region.scale_to(width, height);
}


static cv::Mat to_grey(const ImageViewRGB32& image){
    cv::Mat grey;
    cv::cvtColor(to_OpenCV_ref(image), grey, cv::COLOR_BGRA2GRAY);
    return grey;
}

static bool is_flat(const cv::Mat& grey){
    cv::Scalar mean;
    cv::Scalar stddev;
    cv::meanStdDev(grey, mean, stddev);
    return stddev[0] <= 0;
}

double eye_crop_similarity(const ImageViewRGB32& a, const ImageViewRGB32& b){
    if (!a || !b || a.width() != b.width() || a.height() != b.height()){
        return -1;
    }
    cv::Mat grey_a = to_grey(a);
    cv::Mat grey_b = to_grey(b);
    if (is_flat(grey_a) || is_flat(grey_b)){
        return -1;
    }
    cv::Mat scores;
    cv::matchTemplate(grey_a, grey_b, scores, cv::TM_CCOEFF_NORMED);
    double best = -1;
    cv::minMaxLoc(scores, nullptr, &best);
    return best;
}


double eye_crop_best_match(const ImageViewRGB32& region, const ImageViewRGB32& patch){
    if (!region || !patch || region.width() < patch.width() || region.height() < patch.height()){
        return -1;
    }
    cv::Mat patch_grey = to_grey(patch);
    if (is_flat(patch_grey)){
        return -1;
    }
    cv::Mat scores;
    cv::matchTemplate(to_grey(region), patch_grey, scores, cv::TM_CCOEFF_NORMED);
    double best = -1;
    cv::minMaxLoc(scores, nullptr, &best);
    //  Written this way so a NaN score is rejected too.
    return best >= -1 ? best : -1;
}


static ImageRGB32 pixel_median(const std::vector<ImageViewRGB32>& patches){
    size_t width = patches[0].width();
    size_t height = patches[0].height();
    ImageRGB32 median(width, height);
    std::vector<uint8_t> values(patches.size());
    size_t middle = patches.size() / 2;
    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            uint32_t pixel = 0xff000000;
            for (uint32_t shift = 0; shift < 24; shift += 8){
                for (size_t c = 0; c < patches.size(); c++){
                    values[c] = (uint8_t)((patches[c].pixel(x, y) >> shift) & 0xff);
                }
                std::nth_element(values.begin(), values.begin() + middle, values.end());
                pixel |= (uint32_t)values[middle] << shift;
            }
            median.pixel(x, y) = pixel;
        }
    }
    return median;
}

static double median_of(std::vector<double> values){
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}


RecordedEye build_open_eye_template(
    const std::vector<ImageRGB32>& eye_crops,
    const std::vector<ImageRGB32>& search_regions
){
    RecordedEye result;

    //  Pass 1: the median of the fixed eye crops.
    std::vector<ImageViewRGB32> fixed;
    std::vector<ImageViewRGB32> regions;
    fixed.reserve(eye_crops.size());
    regions.reserve(eye_crops.size());
    for (size_t c = 0; c < eye_crops.size() && c < search_regions.size(); c++){
        const ImageRGB32& crop = eye_crops[c];
        if (!crop || !search_regions[c]){
            continue;
        }
        if (!fixed.empty() && (
            crop.width() != fixed[0].width() || crop.height() != fixed[0].height()
        )){
            continue;
        }
        fixed.emplace_back(crop);
        regions.emplace_back(search_regions[c]);
    }
    //  With fewer than 5 frames, a blink could still be the median.
    if (fixed.size() < 5){
        return result;
    }
    ImageRGB32 first = pixel_median(fixed);
    cv::Mat first_grey = to_grey(first);
    if (is_flat(first_grey)){
        return result;
    }
    size_t width = first.width();
    size_t height = first.height();

    //  Pass 2: wherever that sits in each frame's search region.
    std::vector<ImageRGB32> aligned;
    aligned.reserve(regions.size());
    for (const ImageViewRGB32& region : regions){
        if (region.width() < width || region.height() < height){
            continue;
        }
        cv::Mat scores;
        cv::matchTemplate(to_grey(region), first_grey, scores, cv::TM_CCOEFF_NORMED);
        cv::Point best;
        cv::minMaxLoc(scores, nullptr, nullptr, nullptr, &best);
        if (best.x < 0 || best.y < 0){
            continue;
        }
        ImageRGB32 patch(width, height);
        for (size_t y = 0; y < height; y++){
            for (size_t x = 0; x < width; x++){
                patch.pixel(x, y) = region.pixel((size_t)best.x + x, (size_t)best.y + y);
            }
        }
        aligned.emplace_back(std::move(patch));
    }
    if (aligned.size() < 5){
        return result;
    }
    std::vector<ImageViewRGB32> aligned_views(aligned.begin(), aligned.end());
    ImageRGB32 recorded = pixel_median(aligned_views);
    if (is_flat(to_grey(recorded))){
        return result;
    }

    std::vector<double> scores;
    scores.reserve(aligned.size());
    for (const ImageRGB32& patch : aligned){
        scores.emplace_back(eye_crop_similarity(patch, recorded));
    }
    result.consistency = median_of(std::move(scores));
    result.image = std::move(recorded);
    return result;
}


EyeCaptureResult record_eye_templates(
    Logger& logger,
    VideoFeed& video,
    CancellableScope& scope,
    const std::vector<BdspEyeTemplate>& eyes,
    const EyeCaptureConfig& config
){
    EyeCaptureResult result;

    //  Crop as each frame arrives rather than holding thirty full frames.
    std::vector<std::vector<ImageRGB32>> eye_crops(eyes.size());
    std::vector<std::vector<ImageRGB32>> search_regions(eyes.size());
    size_t frames = 0;
    for (size_t c = 0; c < config.frames; c++){
        scope.wait_for(config.frame_period);
        VideoSnapshot shot = video.snapshot();
        if (!shot){
            continue;
        }
        frames++;
        for (size_t e = 0; e < eyes.size(); e++){
            eye_crops[e].emplace_back(crop_at_reference_scale(shot, eyes[e].eye_box));
            search_regions[e].emplace_back(crop_at_reference_scale(shot, eyes[e].search_box));
        }
    }

    std::string report;
    std::string failed;
    for (size_t e = 0; e < eyes.size(); e++){
        const BdspEyeTemplate& eye = eyes[e];
        RecordedEye recorded = build_open_eye_template(eye_crops[e], search_regions[e]);
        report += (report.empty() ? "" : ", ") + eye.label + " "
            + (recorded.image ? tostr_default(recorded.consistency) : "none");
        if (!recorded.image || recorded.consistency < config.minimum_consistency){
            failed += (failed.empty() ? "" : ", ") + eye.label;
        }
        result.eyes.emplace_back(std::move(recorded.image));
        result.consistency.emplace_back(recorded.consistency);
    }
    std::string message = "Recorded eye templates from " + std::to_string(frames)
        + " frames (consistency): " + report + ".";
    if (failed.empty()){
        logger.info(message, COLOR_BLUE);
    }else{
        logger.warning(message);
    }

    if (!failed.empty()){
        result.failure_reason = "could not record a steady open eye for " + failed
            + " (consistency below " + tostr_default(config.minimum_consistency)
            + "). The character was probably moving, or is not where the box expects.";
        return result;
    }
    result.success = true;
    return result;
}


static bool is_iris_color(PokemonEyeLook::Iris iris, int r, int g, int b){
    switch (iris){
    case PokemonEyeLook::Iris::Yellow:
        return r > 90 && std::min(r, g) - b > 50 && std::abs(r - g) < 60;
    case PokemonEyeLook::Iris::Red:
        return r > 120 && r - std::max(g, b) > 50;
    }
    return false;
}

//  Cut out the eye around its iris.
//  Returns a null image if the iris isn't seen, such as during a blink.
static ImageRGB32 crop_around_iris(const ImageViewRGB32& region, const PokemonEyeLook& look){
    size_t count = 0;
    size_t total_x = 0;
    size_t total_y = 0;
    for (size_t y = 0; y < region.height(); y++){
        for (size_t x = 0; x < region.width(); x++){
            uint32_t pixel = region.pixel(x, y);
            int r = (pixel >> 16) & 255;
            int g = (pixel >> 8) & 255;
            int b = pixel & 255;
            if (is_iris_color(look.iris, r, g, b)){
                count++;
                total_x += x;
                total_y += y;
            }
        }
    }
    if (count < 30){
        return ImageRGB32();
    }
    size_t x = total_x / count;
    size_t y = total_y / count;
    if (x < look.left || y < look.up
        || x - look.left + look.width > region.width() || y - look.up + look.height > region.height()
    ){
        return ImageRGB32();
    }
    ImageRGB32 eye(look.width, look.height);
    for (size_t r = 0; r < look.height; r++){
        for (size_t c = 0; c < look.width; c++){
            eye.pixel(c, r) = region.pixel(x - look.left + c, y - look.up + r);
        }
    }
    return eye;
}

EyeCaptureResult record_swaying_eye(
    Logger& logger,
    VideoFeed& video,
    CancellableScope& scope,
    const std::string& label,
    const ImageFloatBox& search_box,
    const PokemonEyeLook& look,
    const EyeCaptureConfig& config
){
    EyeCaptureResult result;

    std::vector<ImageRGB32> regions;
    std::vector<ImageRGB32> eyes;
    for (size_t c = 0; c < config.frames; c++){
        scope.wait_for(config.frame_period);
        VideoSnapshot shot = video.snapshot();
        if (!shot){
            continue;
        }
        ImageRGB32 region = crop_at_reference_scale(shot, search_box);
        if (!region){
            continue;
        }
        ImageRGB32 eye = crop_around_iris(region, look);
        if (eye){
            eyes.emplace_back(std::move(eye));
        }
        regions.emplace_back(std::move(region));
    }

    double best_consistency = -1;
    size_t best = 0;
    for (size_t e = 0; e < eyes.size(); e++){
        std::vector<double> scores;
        scores.reserve(regions.size());
        for (const ImageRGB32& region : regions){
            scores.emplace_back(eye_crop_best_match(region, eyes[e]));
        }
        double consistency = median_of(std::move(scores));
        if (consistency > best_consistency){
            best_consistency = consistency;
            best = e;
        }
    }

    bool found = eyes.size() >= 5 && best_consistency >= config.minimum_consistency;
    std::string message = "Found the eye of " + label + " in " + std::to_string(eyes.size()) + " of "
        + std::to_string(regions.size()) + " frames (consistency "
        + tostr_default(best_consistency) + ").";
    if (found){
        logger.info(message, COLOR_BLUE);
    }else{
        logger.warning(message);
    }
    if (!found){
        result.failure_reason = "could not find a steady open eye for " + label;
        return result;
    }
    result.eyes.emplace_back(std::move(eyes[best]));
    result.consistency.emplace_back(best_consistency);
    result.success = true;
    return result;
}


}
}
}
