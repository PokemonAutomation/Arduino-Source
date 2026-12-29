/*  Camera Widget (Qt6)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Intercept video frames and directly paint them to the screen.
 *  There is no hardware acceleration.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_Qt6VideoWidget_H
#define PokemonAutomation_VideoPipeline_Qt6VideoWidget_H

#include <QWidget>
#include <atomic>
#include "CommonFramework/Tools/StatAccumulator.h"
#include "CommonFramework/VideoPipeline/VideoSource.h"
#include "CommonFramework/VideoPipeline/CameraInfo.h"
#include "CommonFramework/VideoPipeline/VideoFrameCache.h"
#include "CommonFramework/VideoPipeline/SnapshotManager.h"
#include "VideoFrameQt.h"
#include "VideoFrameRhiWidget.h"
#include "CameraImplementations.h"
#include "QCameraWorker.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace CameraQt6QVideoSink{


enum class Display{
    CPU,    //  Paint the frames with QPainter.
    GPU,    //  Draw the frames with QRhi. Needs Qt 6.7.
};


class CameraBackend : public PokemonAutomation::CameraBackend{
public:
    CameraBackend(Display display = Display::CPU)
        : m_display(display)
    {}

    //  Get all cameras' info.
    //  Note: to avoid freezing the UI while launching the application, the camera backend when
    //  constructed, use a separate thread to query and load camera info. If you call
    //  `get_all_cameras()` immediately after the backend is constructed, it may not give you
    //  all cameras' info.
    virtual std::vector<CameraInfo> get_all_cameras() const override;
    virtual std::string get_camera_name(const CameraInfo& info) const override;

    virtual std::unique_ptr<VideoSource> make_video_source(
        Logger& logger,
        const CameraInfo& info,
        Resolution resolution,
        VideoFormat format,
        FramesPerSecond fps
    ) const override;

private:
    Display m_display;
};



class CameraVideoSource : public VideoSource{
public:
    virtual ~CameraVideoSource();
    CameraVideoSource(
        Logger& logger,
        Display display,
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
//    void set_video_output(QGraphicsVideoItem& item);


private:
    friend class CameraVideoDisplay;
    friend class CameraVideoRhiDisplay;

    Logger& m_logger;
    Display m_display;
    Resolution m_resolution;
    VideoFormat m_format;
    FramesPerSecond m_fps;

    //  The camera, capture session and video sink live on a Qt event thread
    //  (see QCameraWorker), so frame delivery never has to pass through the
    //  GUI thread. The thread pool owns the object; this pointer is valid
    //  until the source's destructor removes it.
    QCameraWorker* m_worker = nullptr;

    VideoFormatSet m_formats;


private:
    QVideoFrameDuplicateFilter m_duplicate_filter;
    VideoFrameCache m_last_frame;
    SnapshotManager m_snapshot_manager;
};


class CameraVideoDisplay : public QWidget, private VideoFrameListener{
public:
    ~CameraVideoDisplay();
    CameraVideoDisplay(QWidget* parent, CameraVideoSource& source);

private:
    virtual void on_frame(std::shared_ptr<const VideoFrame> frame) override;
    virtual void paintEvent(QPaintEvent* event) override;

private:
    CameraVideoSource& m_source;
    //  Single-slot flow control without a CAS: local event counters.
    //  m_posted_count goes up by 1 each time a repaint is queued for the GUI
    //  thread (the sink's emit thread: the camera worker thread on Linux, the
    //  capture callback thread on Windows; release store); m_consumed_count
    //  goes up by 1 each time the queued handler runs (GUI thread, release
    //  store). Both are read with acquire loads; each counter is advanced only
    //  by its owning thread, so posted != consumed means a repaint is pending
    //  and equality is wrap-safe at any counter width. At most one repaint is
    //  ever queued. paintEvent() reads the frame from the source's cache
    //  (which is thread-safe), so no frame state crosses threads.
    std::atomic<size_t> m_posted_count{0};
    std::atomic<size_t> m_consumed_count{0};

    LifetimeSanitizer m_sanitizer;
};

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
class CameraVideoRhiDisplay : public VideoFrameRhiWidget, private VideoFrameListener{
public:
    ~CameraVideoRhiDisplay();
    CameraVideoRhiDisplay(QWidget* parent, CameraVideoSource& source);

private:
    virtual void on_frame(std::shared_ptr<const VideoFrame> frame) override;
    virtual void on_frame_rendered() override;

private:
    CameraVideoSource& m_source;
};
#endif
















}
}
#endif
