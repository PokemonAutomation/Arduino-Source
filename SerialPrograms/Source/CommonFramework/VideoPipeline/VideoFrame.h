/*  Video Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A frame from a video source. Each backend derives from it with its own frame storage.
 *
 */

#ifndef PokemonAutomation_VideoFrame_H
#define PokemonAutomation_VideoFrame_H

#include <memory>
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "YUVFrameConversion.h"

namespace PokemonAutomation{


class VideoFrame{
public:
    WallClock timestamp;

    VideoFrame(const VideoFrame&) = delete;
    void operator=(const VideoFrame&) = delete;

    virtual ~VideoFrame() = default;
    explicit VideoFrame(WallClock p_timestamp)
        : timestamp(p_timestamp)
    {}

    //  Return the frame in RGB. Return an empty image if it can't be converted.
    virtual ImageRGB32 to_ImageRGB32(bool force_full_range) const = 0;

    //  Map the frame's YUV planes for reading. Return nullptr if the frame isn't in a
    //  layout `can_convert_YUV_frame()` accepts, or can't be mapped.
    //  Threads may map the same frame at the same time.
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const = 0;
};



}
#endif
