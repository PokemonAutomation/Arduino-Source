/*  Video Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoFrameQt_H
#define PokemonAutomation_VideoFrameQt_H

#include <atomic>
#include <memory>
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
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const override;
};

//  Return the frame's QVideoFrame, or nullptr if it isn't a `QtVideoFrame`.
const QVideoFrame* to_QVideoFrame(const VideoFrame& frame);


//  Skips duplicate frames: a frame with a start time that isn't newer than the last
//  accepted frame's. Frames without a start time are always accepted.
class QVideoFrameDuplicateFilter{
public:
    //  Return true if the frame is new. Call this from one thread at a time.
    bool accept(const QVideoFrame& frame);

private:
    std::atomic<qint64> m_last_start_time{-1};
};

}
#endif
