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

#include <memory>
#include "VideoFrame.h"

namespace PokemonAutomation{


class CopiedYUVFrame : public VideoFrame{
public:
    //  Copy the planes of "source". The copy's rows are packed with no padding.
    //  "source" must be valid for its layout and size: the planes `YUVFrameView` names.
    CopiedYUVFrame(WallClock timestamp, const YUVFrameView& source);

    virtual ImageRGB32 to_ImageRGB32(bool force_full_range) const override;
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const override;

private:
    //  The mapped frames share the bytes, so they outlive this frame.
    std::shared_ptr<const uint8_t[]> m_bytes;
    YUVFrameView m_view;
};



}
#endif
