/*  Camera Widget (Qt6 QQuickWidget)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Use QML QQuickWidget.
 *  This is hardware accelerated.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_Qt6_QQuickWidget_H
#define PokemonAutomation_VideoPipeline_Qt6_QQuickWidget_H

#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>
#include <QQuickWidget>
#include "CommonFramework/Tools/StatAccumulator.h"
#include "CommonFramework/VideoPipeline/VideoSource.h"
#include "CommonFramework/VideoPipeline/CameraInfo.h"
#include "CommonFramework/VideoPipeline/VideoFrameCache.h"
#include "CommonFramework/VideoPipeline/SnapshotManager.h"
#include "VideoFrameQt.h"
#include "CameraImplementations.h"
#include "QCameraWorker.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace CameraQt6_QQuickWidget{


class CameraBackend : public PokemonAutomation::CameraBackend{
public:
    //  Get all cameras' info.
    //  Note: to avoid freezing the UI while launching the application, the
    //  camera backend when constructed, use a separate thread to query and load
    //  camera info. If you call `get_all_cameras()` immidiately after the
    //  backend is constructed, it may not give you all cameras' info.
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
//    void set_video_output(QGraphicsVideoItem& item);


private:
    friend class CameraVideoDisplay;

    std::unique_ptr<QObject> m_metaobject;

    Logger& m_logger;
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
    //  The frame cache and the delivered-frame counter are shared with the
    //  queued GUI lambdas via shared_ptr, so they stay alive if a queued
    //  event is still pending when the source is destroyed.
    struct FrameState {
        explicit FrameState(Logger& logger)
            : cache(logger)
            , m_logger(logger)
            , m_stats_frame_age("QuickWidget Frame Age", "ms", 1000, std::chrono::seconds(10))
        {}
        VideoFrameCache cache;

        //  Single-slot flow control without a CAS: local event counters.
        //  The sink's emit thread (the camera worker thread on Linux, the
        //  capture callback thread on Windows) increments posted_count when it
        //  queues a delivery (release store); the GUI thread increments
        //  consumed_count when the queued handler runs (release store). Both
        //  read with acquire loads.
        //  Each counter only ever goes up by 1 per event, so posted != consumed
        //  means a delivery is pending and equality is wrap-safe at any width.
        //  At most one event is ever in flight.
        std::atomic<size_t> posted_count{0};
        std::atomic<size_t> consumed_count{0};
        //  Seqnum of the last frame rendered by the queued GUI lambda. Only
        //  touched on the GUI thread. Used to skip redundant re-renders while
        //  the GUI catches up (several queued events may carry the same frame).
        size_t last_rendered_seqnum{0};

        //  Reports a rendered frame to the source's listeners. Set while the
        //  source is alive and cleared in its destructor (which runs on the
        //  GUI thread, like the queued lambdas), so a pending event can't
        //  outlive the source.
        std::function<void(WallClock)> report_rendered;

        //  Age of each frame when it reaches the display: the time between the
        //  frame arriving in the cache and the GUI thread rendering it. A large
        //  value means the GUI thread was slow to process the queued delivery.
        //  Reported periodically, in the same manner as the ConvertFrame stats.
        Logger& m_logger;
        PeriodicStatsReporterI32 m_stats_frame_age;
    };

    std::shared_ptr<FrameState> m_frame_state;
    QVideoFrameDuplicateFilter m_duplicate_filter;
    SnapshotManager m_snapshot_manager;
};



class CameraVideoDisplay : public QQuickWidget{
public:
    virtual ~CameraVideoDisplay();
    CameraVideoDisplay(QWidget* parent);

    //  QQuickWidget drops mouseReleaseEvent.
    virtual void mousePressEvent(QMouseEvent* event) override{
        QWidget::mousePressEvent(event);
    }
    virtual void mouseReleaseEvent(QMouseEvent* event) override{
        QWidget::mouseReleaseEvent(event);
    }

private:
    LifetimeSanitizer m_sanitizer;
};
















}
}
#endif
