/*  Camera Widget (Qt6.5)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Use QGraphicsScene to display the video.
 *
 *  This is a failed attempt to get hardware acceleration.
 *  QGraphicsScene does not do hardware acceleration.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_Qt65VideoWidget_H
#define PokemonAutomation_VideoPipeline_Qt65VideoWidget_H

#include <QCameraDevice>
#include <QMediaCaptureSession>
#include <QVideoFrame>
#include <QVideoWidget>
#include <QGraphicsView>
#include <QGraphicsVideoItem>
#include "CommonFramework/Tools/StatAccumulator.h"
#include "CommonFramework/VideoPipeline/VideoSource.h"
#include "CommonFramework/VideoPipeline/CameraInfo.h"
#include "CommonFramework/VideoPipeline/VideoFrameCache.h"
#include "CommonFramework/VideoPipeline/SnapshotManager.h"
#include "VideoFrameQt.h"
#include "CameraImplementations.h"

//#include <iostream>
//using std::cout;
//using std::endl;

class QCamera;
class QVideoSink;

namespace PokemonAutomation{
namespace CameraQt65QMediaCaptureSession{

class VideoDisplayWidget;


class CameraBackend : public PokemonAutomation::CameraBackend{
public:
    virtual std::vector<CameraInfo> get_all_cameras() const override;
    virtual std::string get_camera_name(const CameraInfo& info) const override;

    virtual std::unique_ptr<VideoSource> make_video_source(
        Logger& logger,
        const CameraInfo& info,
        Resolution resolution,
        VideoFormat format,
        FramesPerSecond fps
    ) const override;
};


class StaticQGraphicsView : public QGraphicsView{
public:
    StaticQGraphicsView(QWidget* parent)
        : QGraphicsView(parent)
    {
        setContentsMargins(QMargins(0, 0, 0, 0));
        setFrameShape(QFrame::NoFrame);
        setStyleSheet("QGraphicsView { border-style: none; }");
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setFocusPolicy(Qt::FocusPolicy::NoFocus);
        //  Frames are drawn by QPainter::drawImage() scaled to the widget size.
        //  Without this, the scaling is nearest-neighbor and edges shimmer.
        setRenderHint(QPainter::SmoothPixmapTransform);
    }

    virtual void wheelEvent(QWheelEvent* e) override{
        QFrame::wheelEvent(e);
    }
    virtual void resizeEvent(QResizeEvent* e) override{
        QFrame::resizeEvent(e);
    }

    //  QGraphicsView doesn't like to propagate mouse events.
    //  https://forum.qt.io/topic/152138/struggling-with-mouse-events/2
    virtual void mousePressEvent(QMouseEvent* event) override{
        QWidget::mousePressEvent(event);
    }
    virtual void mouseReleaseEvent(QMouseEvent* event) override{
        QWidget::mouseReleaseEvent(event);
    }
    virtual void mouseMoveEvent(QMouseEvent* event) override{
        QWidget::mouseMoveEvent(event);
    }

};





class CameraVideoSource : public VideoSource{
public:
    virtual ~CameraVideoSource();
    CameraVideoSource(
        Logger& logger,
        const CameraInfo& info,
        Resolution desired_resolution,
        VideoFormat desired_format,
        FramesPerSecond desired_fps
    );

    virtual Resolution current_resolution() const override{
        return m_resolution;
    }
    virtual VideoFormat current_format() const override{
        return m_format;
    }
    virtual FramesPerSecond current_fps() const override{
        return m_fps;
    }
    virtual const VideoFormatSet& supported_formats() const override{
        return m_formats;
    }

    virtual VideoSnapshot snapshot_latest_blocking() override{
        return m_snapshot_manager.snapshot_latest_blocking();
    }
    virtual VideoSnapshot snapshot_recent_nonblocking(WallClock min_time) override{
        return m_snapshot_manager.snapshot_recent_nonblocking(min_time);
    }

    virtual QWidget* make_display_QtWidget(QWidget* parent) override;

private:
    void init(
        const CameraInfo& info,
        Resolution desired_resolution,
        VideoFormat desired_format,
        FramesPerSecond desired_fps
    );
    void set_video_output(QGraphicsVideoItem& item);


private:
    friend class CameraVideoDisplay;

    std::unique_ptr<QObject> m_metaobject;

    Logger& m_logger;
    Resolution m_resolution;
    VideoFormat m_format;
    FramesPerSecond m_fps;

    std::unique_ptr<QCamera> m_camera;
    std::unique_ptr<QVideoSink> m_video_sink;
    std::unique_ptr<QMediaCaptureSession> m_capture_session;

    VideoFormatSet m_formats;


private:
    QVideoFrameDuplicateFilter m_duplicate_filter;
    VideoFrameCache m_last_frame;
    SnapshotManager m_snapshot_manager;
};


class CameraVideoDisplay : public QWidget{
public:
    CameraVideoDisplay(QWidget* parent, CameraVideoSource& source);

private:
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    CameraVideoSource& m_source;

    StaticQGraphicsView* m_view;
    QGraphicsScene m_scene;
    QGraphicsVideoItem m_video;

    LifetimeSanitizer m_sanitizer;
};






}
}
#endif
