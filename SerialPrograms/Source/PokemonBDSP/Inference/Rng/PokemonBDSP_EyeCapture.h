/*  BDSP Eye Capture
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EyeCapture_H
#define PokemonAutomation_PokemonBDSP_EyeCapture_H

#include <stddef.h>
#include <string>
#include <vector>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "PokemonBDSP_EyeBlinkDetector.h"

namespace PokemonAutomation{
    class CancellableScope;
    class Logger;
    class VideoFeed;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Crop a box out of a frame, rescaled to BDSP_TEMPLATE_REFERENCE_HEIGHT,
//  which is the scale EyeBlinkDetector matches at.
//  Returns a null image if the box is empty.
ImageRGB32 crop_at_reference_scale(const ImageViewRGB32& frame, const ImageFloatBox& box);

//  Zero-normalized cross correlation of two equally sized crops.
//  -1 if they cannot be compared (different sizes, or either is a flat colour).
double eye_crop_similarity(const ImageViewRGB32& a, const ImageViewRGB32& b);

//  Best zero-normalized cross correlation of "patch" anywhere inside "region",
//  so a patch that has shifted by a few pixels still scores well.
//  -1 if they cannot be compared (patch larger than region, or patch a flat colour).
double eye_crop_best_match(const ImageViewRGB32& region, const ImageViewRGB32& patch);


struct EyeCaptureConfig{
    //  Sampled over frames * frame_period, so the default watches for about three seconds.
    size_t frames = 30;
    Milliseconds frame_period = std::chrono::milliseconds(100);

    //  The median correlation of each frame against the recorded template.
    //  A still, open eye scores well above this; a character still walking,
    //  or a box on the wrong thing, does not.
    double minimum_consistency = 0.80;
};


struct RecordedEye{
    //  At BDSP_TEMPLATE_REFERENCE_HEIGHT scale, whatever the capture resolution was.
    ImageRGB32 image;
    double consistency = -1;
};


//  Build an open-eye template from frames of a still scene,
//  given each frame's crop of the eye box and of the search box (both from crop_at_reference_scale).
//
//  The eye is open for the large majority of any few seconds (a blink lasts a fraction of a tick),
//  so the pixel-wise median over the frames is the open eye:
//  blinks drop out without having to be detected, and sensor noise averages away.
//
//  Two passes.
//  The first takes the median of the fixed eye crops.
//  The second re-locates that within each frame's search region and takes the median again,
//  so a small idle sway does not smear the result.
RecordedEye build_open_eye_template(
    const std::vector<ImageRGB32>& eye_crops,
    const std::vector<ImageRGB32>& search_regions
);


struct EyeCaptureResult{
    bool success = false;
    std::vector<ImageRGB32> eyes;   //  one per watched eye, in order
    std::vector<double> consistency;
    std::string failure_reason;
};

//  Sample the screen for a few seconds and record a template for each eye.
//  The scene must already be still: call it once the characters are in position.
EyeCaptureResult record_eye_templates(
    Logger& logger,
    VideoFeed& video,
    CancellableScope& scope,
    const std::vector<BdspEyeTemplate>& eyes,
    const EyeCaptureConfig& config = EyeCaptureConfig()
);

//  How to find a Pokemon's own eye and see it blink.
//  The defaults are for Mesprit.
struct PokemonEyeLook{
    enum class Iris{
        Yellow,
        Red,
    };
    Iris iris = Iris::Yellow;

    //  The part of the eye to match, in pixels at BDSP_TEMPLATE_REFERENCE_HEIGHT.
    //  "left" and "up" are how far its corner is from the middle of the iris.
    size_t left = 14;
    size_t up = 14;
    size_t width = 32;
    size_t height = 24;

    //  How far the match has to fall to count as a blink.
    //  This must be more than swaying lowers it by, and less than a blink does.
    double blink_threshold = 0.15;
};

//  The same for a Pokemon that sways too far for a fixed eye box, such as Mesprit.
//  The eye is found in each frame by the color of its iris, which must be the only one in "search_box".
//  Of the frames, the eye that looks the most like the others is kept.
EyeCaptureResult record_swaying_eye(
    Logger& logger,
    VideoFeed& video,
    CancellableScope& scope,
    const std::string& label,
    const ImageFloatBox& search_box,
    const PokemonEyeLook& look,
    const EyeCaptureConfig& config = EyeCaptureConfig()
);


}
}
}
#endif
