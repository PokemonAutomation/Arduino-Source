/*  BDSP Eye Blink Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EyeBlinkDetector_H
#define PokemonAutomation_PokemonBDSP_EyeBlinkDetector_H

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <utility>
#include <vector>
#include <opencv2/core/mat.hpp>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayTypes.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"

namespace PokemonAutomation{
    class VideoOverlay;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Rescale a search region to the equivalent from a 1080p capture
const size_t BDSP_TEMPLATE_REFERENCE_HEIGHT = 1080;


class EyeBlinkDetector{
public:
    EyeBlinkDetector(const ImageViewRGB32& open_eye, ImageFloatBox search_box);

    //  Best normalized cross-correlation of the eye template
    double match(const ImageViewRGB32& frame) const{
        return match(frame, nullptr);
    }
    //  Also reports where the best match sat, as a box relative to the whole frame.
    //  Left untouched if the frame could not be matched.
    double match(const ImageViewRGB32& frame, ImageFloatBox* location) const;

    const ImageFloatBox& search_box() const{ return m_search_box; }
    size_t template_width() const{ return (size_t)m_template.cols; }
    size_t template_height() const{ return (size_t)m_template.rows; }

private:
    cv::Mat m_template;
    ImageFloatBox m_search_box;
};


struct BlinkMatchSample{
    WallClock timestamp;
    double match;
};


struct BdspEyeTemplate{
    std::string label;
    ImageFloatBox eye_box;      //  where the template came from
    ImageFloatBox search_box;   //  a larger area the template is matched within
    uint8_t slot = 0;           //  which of the scene's humanoid rolls in each tick this eye shows
};


//  Draws a box on the overlay that follows the matched eye from frame to frame,
//  rather than the static search box, so the user can see the template tracking the sway.
class EyeBlinkWatcher : public VisualInferenceCallback{
public:
    EyeBlinkWatcher(
        std::string label,
        const ImageViewRGB32& open_eye,
        ImageFloatBox search_box,
        VideoOverlay& overlay,
        Color color = COLOR_RED
    );
    ~EyeBlinkWatcher();
    EyeBlinkWatcher(const EyeBlinkWatcher&) = delete;
    void operator=(const EyeBlinkWatcher&) = delete;

    const std::string& label() const{ return m_label; }
    const ImageFloatBox& search_box() const{ return m_detector.search_box(); }

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    std::vector<BlinkMatchSample> samples() const;
    size_t sample_count() const;
    double last_match() const;

    void discard_before(WallClock keep_from);

    //  Put another watcher's samples ahead of this one's, when the same eye is watched in a new box.
    //  Samples from the same time or later than this watcher's first are left out.
    void add_earlier_samples(const std::vector<BlinkMatchSample>& earlier);

    //  Remove the tracking box from the overlay, for while the eye is covered.
    //  It comes back once the eye is matched again.
    void hide_tracking_box();

    //  Developer aid: also save every frame's search region, at reference scale,
    //  as <folder><epoch milliseconds>.png, so blink reads can be checked frame by frame after the fact.
    //  Set before the watcher starts running; empty turns it off.
    void save_crops_to(std::string folder){ m_crop_folder = std::move(folder); }

private:
    void move_tracking_box(const ImageFloatBox& location, WallClock timestamp);

private:
    std::string m_label;
    EyeBlinkDetector m_detector;

    VideoOverlay& m_overlay;
    SpinLock m_tracking_lock;
    OverlayBox m_tracking_a;
    OverlayBox m_tracking_b;
    OverlayBox* m_tracking_shown;
    WallClock m_last_tracking_update;

    std::string m_crop_folder;

    //  The newest frame scored. The watcher runs more often than new frames arrive.
    WallClock m_last_frame = WallClock::min();

    mutable SpinLock m_lock;
    std::vector<BlinkMatchSample> m_samples;
    double m_last_match;
};


}
}
}
#endif
