/*  Video Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QVideoFrameFormat>
#include "CommonFramework/VideoPipeline/YUVFrameConversion.h"
#include "VideoFrameQt.h"

namespace PokemonAutomation{


VideoFormat QVideoFrameFormat_to_VideoFormat(QVideoFrameFormat::PixelFormat format){
    switch (format){
    case QVideoFrameFormat::Format_YUV420P:
        return VideoFormat::YUV420P;
    case QVideoFrameFormat::Format_YUYV:
        return VideoFormat::YUYV;
    case QVideoFrameFormat::Format_NV12:
        return VideoFormat::NV12;
    case QVideoFrameFormat::Format_P010:
        return VideoFormat::P010;
    case QVideoFrameFormat::Format_Jpeg:
        return VideoFormat::MJPEG;
    default:
        return VideoFormat::OTHER;
    }
}
QVideoFrameFormat::PixelFormat VideoFormat_to_QVideoFrameFormat(VideoFormat format){
    switch (format){
    case VideoFormat::OTHER:
        return QVideoFrameFormat::Format_Invalid;
    case VideoFormat::YUV420P:
        return QVideoFrameFormat::Format_YUV420P;
    case VideoFormat::YUYV:
        return QVideoFrameFormat::Format_YUYV;
    case VideoFormat::NV12:
        return QVideoFrameFormat::Format_NV12;
    case VideoFormat::P010:
        return QVideoFrameFormat::Format_P010;
    case VideoFormat::MJPEG:
        return QVideoFrameFormat::Format_Jpeg;
    }
    return QVideoFrameFormat::Format_Invalid;
}



ImageRGB32 frame_to_ImageRGB32(const QVideoFrame& frame, bool force_full_range){
    const QVideoFrameFormat format = frame.surfaceFormat();

    YUVFrameView view;
    int planes_needed;
    switch (format.pixelFormat()){
    case QVideoFrameFormat::Format_YUYV:
        view.pixel_format = FramePixelFormat::YUYV;
        planes_needed = 1;
        break;
    case QVideoFrameFormat::Format_UYVY:
        view.pixel_format = FramePixelFormat::UYVY;
        planes_needed = 1;
        break;
    case QVideoFrameFormat::Format_YUV420P:
        view.pixel_format = FramePixelFormat::YUV420P;
        planes_needed = 3;
        break;
    case QVideoFrameFormat::Format_YV12:
        view.pixel_format = FramePixelFormat::YV12;
        planes_needed = 3;
        break;
    case QVideoFrameFormat::Format_NV12:
        view.pixel_format = FramePixelFormat::NV12;
        planes_needed = 2;
        break;
    case QVideoFrameFormat::Format_NV21:
        view.pixel_format = FramePixelFormat::NV21;
        planes_needed = 2;
        break;
    default:
        return ImageRGB32();
    }

    //  Mapping a GPU-backed frame can download it, so reject what we can before.
    view.width = (size_t)frame.width();
    view.height = (size_t)frame.height();
    if (!can_convert_YUV_frame(view.pixel_format, view.width, view.height) || frame.planeCount() < planes_needed){
        return ImageRGB32();
    }

    switch (format.colorSpace()){
    case QVideoFrameFormat::ColorSpace_BT709:
        view.color_space = YUVFrameColorSpace::BT709;
        break;
    case QVideoFrameFormat::ColorSpace_BT601:
        view.color_space = YUVFrameColorSpace::BT601;
        break;
    default:
        view.color_space = YUVFrameColorSpace::Unspecified;
        break;
    }
    if (format.colorRange() == QVideoFrameFormat::ColorRange_Full){
        view.color_range = Kernels::YUVColorRange::Full;
    }

    QVideoFrame source = frame;
    if (!source.map(QVideoFrame::ReadOnly)){
        return ImageRGB32();
    }
    for (int c = 0; c < planes_needed; c++){
        view.planes[c] = {source.bits(c), (size_t)source.bytesPerLine(c)};
    }
    ImageRGB32 image = convert_YUV_frame_to_ImageRGB32(view, force_full_range);
    source.unmap();
    return image;
}


}
