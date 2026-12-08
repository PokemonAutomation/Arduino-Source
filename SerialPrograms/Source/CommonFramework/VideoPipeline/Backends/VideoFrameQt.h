/*  Video Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoFrame_H
#define PokemonAutomation_VideoFrame_H

#include <QVideoFrame>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoFormats.h"

namespace PokemonAutomation{


VideoFormat QVideoFrameFormat_to_VideoFormat(QVideoFrameFormat::PixelFormat format);
QVideoFrameFormat::PixelFormat VideoFormat_to_QVideoFrameFormat(VideoFormat format);



class VideoFrame{
public:
    WallClock timestamp;
    QVideoFrame frame;

    VideoFrame(VideoFrame&&) = default;
    VideoFrame& operator=(VideoFrame&&) = default;
    VideoFrame(const VideoFrame&) = delete;
    void operator=(const VideoFrame&) = delete;

    VideoFrame()
        : timestamp(WallClock::min())
    {}
    VideoFrame(WallClock p_timestamp, QVideoFrame p_frame)
        : timestamp(p_timestamp)
        , frame(std::move(p_frame))
    {}

    void clear(){
        frame = QVideoFrame();
    }
    bool is_valid() const{
        return frame.isValid();
    }
};


//  Given a YUYV, UYVY, YUV420P, YV12, NV12 or NV21 frame, return it in RGB, converted
//  with the kernels in Kernels/YUVConversion/ and the color space and range the frame
//  declares. "force_full_range" treats the frame as full range, for devices that mislabel
//  full range as limited. Return an empty image for other formats, and for sizes the
//  kernels can't convert: an odd width, or an odd height in a 4:2:0 format.
//  `SnapshotManager::convert()` calls it in place of QVideoFrame::toImage().
ImageRGB32 frame_to_ImageRGB32(const QVideoFrame& frame, bool force_full_range);

}
#endif
