/*  Video Pipeline Options
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoPipelineOptions_H
#define PokemonAutomation_VideoPipeline_VideoPipelineOptions_H

#include "Common/Cpp/Options/GroupOption.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Backends/CameraImplementations.h"

//  On Linux and macOS, the video pipeline converts YUV camera frames to RGB with our own
//  kernels in place of Qt's QVideoFrame::toImage(). See `frame_to_ImageRGB32()`.
//  - On Linux, Qt can convert on the CPU, and that code ignores the color range the frame
//    declares. Full range sources then come out over-saturated.
//  - On macOS, Qt converts on the GPU. Our NEON kernel is faster.
//  Windows uses Qt's conversion.
#if defined(__linux__) || defined(__APPLE__)
#define PA_USE_YUV_CONVERSION_KERNELS
#endif

namespace PokemonAutomation{


class VideoPipelineOptions : public GroupOption{
public:
    VideoPipelineOptions()
        : GroupOption(
            "Video Pipeline",
            LockMode::LOCK_WHILE_RUNNING,
            GroupOption::EnableMode::ALWAYS_ENABLED,
            true,
            false
        )
        , SHOW_ALL_FPS(
            "<b>Show all FPS Options:</b><br>"
            "Show all video format/FPS combinations. This is hidden by default since Qt usually ignores the FPS.",
            LockMode::UNLOCK_WHILE_RUNNING,
            false
        )
        , AUTO_RESET_SECONDS(
            "<b>Video Auto-Reset:</b><br>"
            "Attempt to reset the video if this many seconds has elapsed since the last video frame (in order to fix issues with RDP disconnection, etc).<br>"
            "This option is not supported by all video frameworks. Set to a value of 0 to disable Auto-Reset.",
            LockMode::UNLOCK_WHILE_RUNNING,
#if defined(__linux__)
            0 // Default to disabled on linux, auto-resets briefly output black frames
#else
            5
#endif
        )
#ifdef PA_USE_YUV_CONVERSION_KERNELS
        , FORCE_FULL_COLOR_RANGE(
            "<b>Force Full Color Range:</b><br>"
            "Treat YUV frames as full range (0-255) instead of whatever the capture device "
            "reports. Many capture cards deliver full range YUV but do not say so, which makes "
            "saturated colors come out over-saturated and breaks color-based detection. "
            "Symptom: detectors never recognize a state even though the video looks fine. "
            "Only affects the frames sent to detection, not the on-screen preview.",
            LockMode::UNLOCK_WHILE_RUNNING,
            false
        )
        , USE_QT_YUV_CONVERSION(
            "<b>Use Qt's YUV Conversion:</b><br>"
            "Use Qt to convert captured frames to RGB, in place of our own conversion. "
            "On Linux, Qt can ignore the color range the frame declares and assume limited "
            "range, which over-saturates full range sources and breaks color-based detection. "
            "Qt's conversion is also slower. "
            "Only turn this on if our conversion misbehaves on your hardware.",
            LockMode::UNLOCK_WHILE_RUNNING,
            false
        )
#endif
    {
        PA_ADD_OPTION(SHOW_ALL_FPS);
        PA_ADD_OPTION(VIDEO_BACKEND0);

        PA_ADD_OPTION(AUTO_RESET_SECONDS);
#ifdef PA_USE_YUV_CONVERSION_KERNELS
        PA_ADD_OPTION(FORCE_FULL_COLOR_RANGE);
        PA_ADD_OPTION(USE_QT_YUV_CONVERSION);
#endif
    }

public:
    BooleanCheckBoxOption SHOW_ALL_FPS;
    VideoBackendOption VIDEO_BACKEND0;

    SimpleIntegerOption<uint8_t> AUTO_RESET_SECONDS;
#ifdef PA_USE_YUV_CONVERSION_KERNELS
    BooleanCheckBoxOption FORCE_FULL_COLOR_RANGE;
    BooleanCheckBoxOption USE_QT_YUV_CONVERSION;
#endif
};



}
#endif
