/*  BDSP Eye Locator
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EyeLocator_H
#define PokemonAutomation_PokemonBDSP_EyeLocator_H

#include <stddef.h>
#include <string>
#include <vector>
#include <opencv2/core/mat.hpp>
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


struct EyeLocateConfig{
    Milliseconds reference_time = std::chrono::milliseconds(3000);  //  Long enough to cover a full sway animation
    Milliseconds frame_period = std::chrono::milliseconds(33);      //  Fast enough to catch a blink
    Seconds timeout = std::chrono::seconds(60);                     //  Long enough to ensure at least a couple of blinks

    //  sway correction
    double core_inset = 0.15;           //  Remove this fraction of the search box from each side
    double minimum_alignment = 0.50;

    //  handle noise
    double noise_sigmas = 4.0;
    double minimum_difference = 20.0;
    size_t minimum_component_area = 10;
    double maximum_changed_fraction = 0.30;
    int minimum_event_side = 0;         //  events narrower than this (in pixels) are ignored; 0 turns this off

    //  group blink frames together
    Milliseconds event_gap = std::chrono::milliseconds(250);
    Milliseconds maximum_event_duration = std::chrono::milliseconds(700);

    size_t required_blinks = 2;
    double agreement_overlap = 0.30;

    int padding = 2;
    int minimum_eye_side = 5;

    int minimum_template_side = 20;     //  Avoid too tight a crop, which tends to create false positive blinks
    int minimum_slide = 2;

    //  If set (a folder ending in "/"), every crop is also saved there
    //  as <label>/<ref|det>-<milliseconds>.png, so a failure can be replayed offline.
    std::string dump_folder;
};


class EyeLocator{
public:
    explicit EyeLocator(EyeLocateConfig config = EyeLocateConfig());

    //  Phase 1: frames for the open-eyed reference.
    void add_reference(const ImageViewRGB32& crop);
    //  Returns false, with a reason, if the reference cannot be built.
    bool finish_reference(std::string& failure_reason);

    //  Phase 2: returns true once the eye has been located.
    bool add_frame(const ImageViewRGB32& crop, WallClock timestamp);

    bool located() const{ return m_located; }

    //  In pixels of the reference crop.
    //  blink_rect() is where the blinks were seen.
    //  eye_rect() is that padded and grown to the template size.
    const cv::Rect& blink_rect() const{ return m_blink; }
    const cv::Rect& eye_rect() const{ return m_eye; }
    cv::Size crop_size() const{ return m_reference.size(); }

    size_t frames_used() const{ return m_frames_used; }
    size_t frames_skipped() const{ return m_frames_skipped; }
    size_t events_seen() const{ return m_events_seen; }
    size_t events_too_long() const{ return m_events_too_long; }
    size_t places_seen() const{ return m_clusters.size(); }
    size_t best_place_blinks() const;

    //  For diagnosing a failure.
    double threshold_median() const{ return m_threshold_median; }
    size_t events_too_thin() const{ return m_events_too_thin; }
    size_t border_specks() const{ return m_border_specks; }
    size_t largest_change() const{ return m_largest_change; }

private:
    cv::Mat align(const cv::Mat& grey) const;
    void close_event();
    void add_event(const cv::Rect& rect);

private:
    struct Place{
        cv::Rect rect;
        size_t blinks;
    };

    EyeLocateConfig m_config;

    std::vector<cv::Mat> m_reference_frames;
    cv::Mat m_reference;
    cv::Mat m_core_template;
    cv::Point m_inset;

    cv::Mat m_median;       //  CV_8U, centre coordinates
    cv::Mat m_threshold;    //  CV_32F, centre coordinates

    bool m_event_open = false;
    bool m_event_valid = true;
    WallClock m_event_start;
    WallClock m_event_last;
    cv::Rect m_event_rect;

    std::vector<Place> m_clusters;

    bool m_located = false;
    cv::Rect m_blink;
    cv::Rect m_eye;

    size_t m_frames_used = 0;
    size_t m_frames_skipped = 0;
    size_t m_events_seen = 0;
    size_t m_events_too_long = 0;
    size_t m_events_too_thin = 0;
    size_t m_border_specks = 0;
    size_t m_largest_change = 0;
    double m_threshold_median = 0;
};


struct EyeLocateResult{
    bool success = false;
    ImageFloatBox eye_box;
    size_t blinks = 0;
    double seconds = 0;
    std::string failure_reason;
};

//  Watch each eye's search_box until that eye has blinked twice in the same place,
//  and return its eye box.
std::vector<EyeLocateResult> locate_eyes(
    Logger& logger,
    VideoFeed& video,
    CancellableScope& scope,
    const std::vector<BdspEyeTemplate>& eyes,
    const EyeLocateConfig& config = EyeLocateConfig()
);


}
}
}
#endif
