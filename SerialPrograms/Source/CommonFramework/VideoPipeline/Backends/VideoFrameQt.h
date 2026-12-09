/*  Video Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoFrameQt_H
#define PokemonAutomation_VideoFrameQt_H

#include <QVideoFrame>
#include "CommonFramework/VideoPipeline/VideoFormats.h"
#include "CommonFramework/VideoPipeline/VideoFrame.h"

namespace PokemonAutomation{


VideoFormat QVideoFrameFormat_to_VideoFormat(QVideoFrameFormat::PixelFormat format);
QVideoFrameFormat::PixelFormat VideoFormat_to_QVideoFrameFormat(VideoFormat format);



class QtVideoFrame : public VideoFrame{
public:
    QVideoFrame frame;

    QtVideoFrame(WallClock p_timestamp, QVideoFrame p_frame)
        : VideoFrame(p_timestamp)
        , frame(std::move(p_frame))
    {}

    virtual ImageRGB32 to_ImageRGB32(bool force_full_range) const override;
};

//  Return the frame's QVideoFrame, or nullptr if it isn't a `QtVideoFrame`.
const QVideoFrame* to_QVideoFrame(const VideoFrame& frame);


//  Given a YUYV, UYVY, YUV420P, YV12, NV12 or NV21 frame, return it in RGB, converted
//  with the kernels in Kernels/YUVConversion/ and the color space and range the frame
//  declares. "force_full_range" treats the frame as full range, for devices that mislabel
//  full range as limited. Return an empty image for other formats, and for sizes the
//  kernels can't convert: an odd width, or an odd height in a 4:2:0 format.
ImageRGB32 frame_to_ImageRGB32(const QVideoFrame& frame, bool force_full_range);

//  Return the frame in RGB. Use `frame_to_ImageRGB32()`, unless the user chose Qt's
//  YUV conversion (read from `VideoPipelineOptions::USE_QT_YUV_CONVERSION`), and fall
//  back to QVideoFrame::toImage() for what it doesn't handle.
ImageRGB32 QVideoFrame_to_ImageRGB32(const QVideoFrame& frame, bool force_full_range);

}
#endif
