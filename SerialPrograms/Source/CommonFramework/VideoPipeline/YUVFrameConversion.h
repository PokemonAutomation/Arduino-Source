/*  YUV Frame Conversion
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Qt-free description of a YUV video frame, and its conversion to RGB.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_YUVFrameConversion_H
#define PokemonAutomation_VideoPipeline_YUVFrameConversion_H

#include <stddef.h>
#include <stdint.h>
#include "Kernels/YUVConversion/Kernels_YUVConversion.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"

namespace PokemonAutomation{


enum class FramePixelFormat{
    YUYV,       //  Packed 4:2:2: Y0 Cb Y1 Cr. 1 plane.
    UYVY,       //  Packed 4:2:2: Cb Y0 Cr Y1. 1 plane.
    YUV420P,    //  Planar 4:2:0: Y, Cb, Cr. 3 planes.
    YV12,       //  Planar 4:2:0: Y, Cr, Cb. 3 planes.
    NV12,       //  Semi-planar 4:2:0: Y, then Cb Cr pairs. 2 planes.
    NV21,       //  Semi-planar 4:2:0: Y, then Cr Cb pairs. 2 planes.
};

enum class YUVFrameColorSpace{
    Unspecified,    //  BT.601 for SD, BT.709 for HD.
    BT601,
    BT709,
};

struct YUVFramePlane{
    const uint8_t* data = nullptr;
    size_t bytes_per_row = 0;
};

//  The planes are in memory order, so YV12 has its Cr plane before its Cb plane.
//  The caller keeps the memory alive for the call. Each plane covers its rows
//  at "bytes_per_row".
struct YUVFrameView{
    FramePixelFormat pixel_format = FramePixelFormat::YUYV;
    size_t width = 0;
    size_t height = 0;
    YUVFramePlane planes[3];
    YUVFrameColorSpace color_space = YUVFrameColorSpace::Unspecified;
    Kernels::YUVColorRange color_range = Kernels::YUVColorRange::Limited;
};

//  A frame's YUV planes, mapped for reading. The planes of `view()` stay valid
//  until this is destroyed. A backend derives from it to own what it mapped.
class MappedYUVFrame{
public:
    virtual ~MappedYUVFrame() = default;
    const YUVFrameView& view() const{ return m_view; }

protected:
    YUVFrameView m_view;
};


//  Whether the kernels can convert a frame of this size: not an odd width, and
//  not an odd height in a 4:2:0 layout.
bool can_convert_YUV_frame(FramePixelFormat pixel_format, size_t width, size_t height);

//  The coefficients the kernels convert the frame with. "force_full_range" is as in
//  `convert_YUV_frame_to_ImageRGB32()`.
Kernels::YUVCoefficients yuv_frame_coefficients(const YUVFrameView& frame, bool force_full_range);

//  Convert the frame with the kernels in Kernels/YUVConversion/. "force_full_range"
//  treats the frame as full range, for devices that mislabel full range as limited.
//  Return an empty image if `can_convert_YUV_frame()` is false.
ImageRGB32 convert_YUV_frame_to_ImageRGB32(const YUVFrameView& frame, bool force_full_range);



}
#endif
