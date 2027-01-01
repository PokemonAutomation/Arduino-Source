/*  Copied YUV Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A VideoFrame that owns a copy of the planes of a YUV frame. For sources whose
 *  buffers must be handed back right away, like SDL camera frames.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_CopiedYUVFrame_H
#define PokemonAutomation_VideoPipeline_CopiedYUVFrame_H

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include "VideoFrame.h"

namespace PokemonAutomation{


//  Reuses the byte buffers of copied frames, so a stream of frames of one size
//  allocates no buffer per frame. A buffer may outlive the pool it came from.
class CopiedYUVFramePool{
public:
    //  The most buffers kept, unless more than this are in use at once.
    static constexpr size_t MAX_BUFFERS = 8;

    //  The buffer returns to the pool, from any thread, when its last owner lets
    //  go. Buffers of an older size are freed once the last of them has returned.
    std::shared_ptr<uint8_t[]> allocate(size_t bytes);

    //  How many buffers of the latest size exist, in use or not.
    size_t buffers() const;

    //  Only one thread at a time may call allocate() or buffers().

private:
    struct Blocks;
    std::shared_ptr<Blocks> m_blocks;
};


class CopiedYUVFrame : public VideoFrame{
public:
    //  Copy the planes of "source". The copy's rows are packed with no padding.
    //  "source" must be valid for its layout and size: the planes `YUVFrameView` names.
    //  The copy's buffer comes from "pool" when there is one.
    CopiedYUVFrame(WallClock timestamp, const YUVFrameView& source, CopiedYUVFramePool* pool = nullptr);

    virtual ImageRGB32 to_ImageRGB32(bool force_full_range) const override;
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const override;

private:
    //  The mapped frames share the bytes, so they outlive this frame.
    std::shared_ptr<const uint8_t[]> m_bytes;
    YUVFrameView m_view;
};



}
#endif
