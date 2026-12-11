/*  Video Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QVideoFrameFormat>
#include "CommonFramework/ImageTypes/ImageRGB32_Qt.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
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



namespace{

//  The mapped planes of a QVideoFrame. It owns a copy of the frame, so the mapping
//  doesn't depend on the frame it came from.
class MappedQtYUVFrame : public MappedYUVFrame{
public:
    virtual ~MappedQtYUVFrame() override{
        //  Not `m_frame.isMapped()`: copies of a QVideoFrame share their mapping.
        if (m_mapped){
            m_frame.unmap();
        }
    }

    //  Return nullptr if the frame isn't a pixel format the kernels convert, or can't be mapped.
    static std::unique_ptr<MappedQtYUVFrame> make(const QVideoFrame& frame){
        const QVideoFrameFormat format = frame.surfaceFormat();

        std::unique_ptr<MappedQtYUVFrame> mapped(new MappedQtYUVFrame(frame));
        YUVFrameView& view = mapped->m_view;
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
            return nullptr;
        }

        //  Mapping a GPU-backed frame can download it, so reject what we can before.
        view.width = (size_t)frame.width();
        view.height = (size_t)frame.height();
        if (!can_convert_YUV_frame(view.pixel_format, view.width, view.height) || frame.planeCount() < planes_needed){
            return nullptr;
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

        if (!mapped->m_frame.map(QVideoFrame::ReadOnly)){
            return nullptr;
        }
        mapped->m_mapped = true;
        for (int c = 0; c < planes_needed; c++){
            view.planes[c] = {mapped->m_frame.bits(c), (size_t)mapped->m_frame.bytesPerLine(c)};
        }
        return mapped;
    }

private:
    explicit MappedQtYUVFrame(const QVideoFrame& frame)
        : m_frame(frame)
    {}

private:
    QVideoFrame m_frame;
    bool m_mapped = false;
};

ImageRGB32 QVideoFrame_to_ImageRGB32(const QVideoFrame& frame, bool force_full_range){
    //  Convert YUV frames with our own kernels in place of Qt's QVideoFrame::toImage().
    //  They are several times faster. They also use the color range the frame declares,
    //  which Qt's CPU conversion on Linux ignores, and the right matrix for BT.601 full
    //  range, which Qt's GPU conversion gets wrong. Our conversion returns an empty image
    //  for the formats it doesn't handle. Qt converts those below.
    ImageRGB32 image;
    const VideoPipelineOptions& options = *GlobalSettings::instance().VIDEO_PIPELINE;
    if (!options.USE_QT_YUV_CONVERSION){
        std::unique_ptr<MappedQtYUVFrame> mapped = MappedQtYUVFrame::make(frame);
        if (mapped){
            image = convert_YUV_frame_to_ImageRGB32(mapped->view(), force_full_range);
        }
    }
    if (!image){
        QImage qimage = frame.toImage();
        QImage::Format format = qimage.format();
        if (format != QImage::Format_ARGB32 && format != QImage::Format_RGB32){
            qimage = qimage.convertToFormat(QImage::Format_ARGB32);
        }
        image = QImage_to_ImageRGB32(qimage);
    }
    return image;
}

}


ImageRGB32 QtVideoFrame::to_ImageRGB32(bool force_full_range) const{
    return QVideoFrame_to_ImageRGB32(frame, force_full_range);
}

std::unique_ptr<MappedYUVFrame> QtVideoFrame::map_YUV() const{
    return MappedQtYUVFrame::make(frame);
}

const QVideoFrame* to_QVideoFrame(const VideoFrame& frame){
    const QtVideoFrame* qt_frame = dynamic_cast<const QtVideoFrame*>(&frame);
    return qt_frame == nullptr ? nullptr : &qt_frame->frame;
}


bool QVideoFrameDuplicateFilter::accept(const QVideoFrame& frame){
    qint64 start_time = frame.startTime();
    if (start_time != -1 && start_time <= m_last_start_time.load(std::memory_order_relaxed)){
        return false;
    }
    m_last_start_time.store(start_time, std::memory_order_relaxed);
    return true;
}


}
