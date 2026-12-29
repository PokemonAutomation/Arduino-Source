/*  YUV Frame Conversion
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/VideoPipeline/Backends/VideoFrameBufferCache.h"
#include "YUVFrameConversion.h"

namespace PokemonAutomation{


bool can_convert_YUV_frame(FramePixelFormat pixel_format, size_t width, size_t height){
    //  These formats share one Cb and Cr between 2 pixels side by side, and the 4:2:0
    //  ones also between 2 rows. The kernels convert each pixel pair, and each row pair,
    //  together. With an odd width, or an odd height in 4:2:0, they would leave the last
    //  column or row unconverted, so the caller must convert those frames another way.
    if (width == 0 || height == 0 || width % 2 != 0){
        return false;
    }
    switch (pixel_format){
    case FramePixelFormat::YUYV:
    case FramePixelFormat::UYVY:
        return true;
    case FramePixelFormat::YUV420P:
    case FramePixelFormat::YV12:
    case FramePixelFormat::NV12:
    case FramePixelFormat::NV21:
        return height % 2 == 0;
    }
    return false;
}


Kernels::YUVCoefficients yuv_frame_coefficients(const YUVFrameView& frame, bool force_full_range){
    using namespace Kernels;

    YUVColorSpace color_space;
    switch (frame.color_space){
    case YUVFrameColorSpace::BT709:
        color_space = YUVColorSpace::BT709;
        break;
    case YUVFrameColorSpace::BT601:
        color_space = YUVColorSpace::BT601;
        break;
    default:
        //  Undeclared: BT.601 for SD, BT.709 for HD.
        color_space = frame.height > 576 ? YUVColorSpace::BT709 : YUVColorSpace::BT601;
        break;
    }
    const YUVColorRange color_range =
        force_full_range || frame.color_range == YUVColorRange::Full
            ? YUVColorRange::Full
            : YUVColorRange::Limited;
    return yuv_coefficients(color_space, color_range);
}


ImageRGB32 convert_YUV_frame_to_ImageRGB32(const YUVFrameView& frame, bool force_full_range){
    using namespace Kernels;

    const size_t width = frame.width;
    const size_t height = frame.height;
    if (!can_convert_YUV_frame(frame.pixel_format, width, height)){
        return ImageRGB32();
    }

    const YUVCoefficients coefficients = yuv_frame_coefficients(frame, force_full_range);

    //  Take the output buffer from the frame buffer cache, which reuses a block
    //  across frames of the same resolution instead of allocating one per frame.
    ImageRGB32 image = VideoFrameBufferCache::instance().make(Resolution(width, height));
    uint32_t* dst = image.data();
    const size_t dst_bytes_per_row = image.bytes_per_row();

    const YUVFramePlane* planes = frame.planes;
    switch (frame.pixel_format){
    case FramePixelFormat::YUYV:
        convert_YUY2_to_RGB32(
            width, height,
            planes[0].data, planes[0].bytes_per_row,
            dst, dst_bytes_per_row, coefficients
        );
        break;
    case FramePixelFormat::UYVY:
        convert_UYVY_to_RGB32(
            width, height,
            planes[0].data, planes[0].bytes_per_row,
            dst, dst_bytes_per_row, coefficients
        );
        break;
    case FramePixelFormat::YUV420P:
    case FramePixelFormat::YV12:{
        //  YV12 is YUV420P with the two chroma planes swapped.
        const int u = frame.pixel_format == FramePixelFormat::YV12 ? 2 : 1;
        const int v = frame.pixel_format == FramePixelFormat::YV12 ? 1 : 2;
        convert_YUV420P_to_RGB32(
            width, height,
            planes[0].data, planes[0].bytes_per_row,
            planes[u].data, planes[u].bytes_per_row,
            planes[v].data, planes[v].bytes_per_row,
            dst, dst_bytes_per_row, coefficients
        );
        break;
    }
    case FramePixelFormat::NV12:
    case FramePixelFormat::NV21:
        convert_NV12_to_RGB32(
            width, height,
            planes[0].data, planes[0].bytes_per_row,
            planes[1].data, planes[1].bytes_per_row,
            frame.pixel_format == FramePixelFormat::NV21,
            dst, dst_bytes_per_row, coefficients
        );
        break;
    }

    return image;
}



}
