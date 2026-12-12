/*  Camera Widget (Qt6 QQuickWidget)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QByteArray>
#include <QUrl>
#include <QCamera>
#include <QVideoSink>
#include <QQuickItem>
#include "Common/Qt/Redispatch.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "VideoFrameQt.h"
#include "QFormatAggregator.h"
#include "MediaServicesQt6.h"
#include "CameraWidgetQt6_QQuickWidget.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace CameraQt6_QQuickWidget{






std::vector<CameraInfo> CameraBackend::get_all_cameras() const{
    const auto cameras = GlobalMediaServices::instance().get_all_cameras();
    std::vector<CameraInfo> ret;
    for (const auto& info : cameras){
        ret.emplace_back(info.id().toStdString());
    }
    return ret;
}
std::string CameraBackend::get_camera_name(const CameraInfo& info) const{
    const auto cameras = GlobalMediaServices::instance().get_all_cameras();
    for (const auto& camera : cameras){
        if (camera.id().toStdString() == info.device_name()){
            return camera.description().toStdString();
        }
    }
    std::cout << "Error: no such camera for CameraInfo: " << info.device_name() << std::endl;
    return "";
}
std::unique_ptr<VideoSource> CameraBackend::make_video_source(
    Logger& logger,
    const CameraInfo& info,
    Resolution resolution,
    VideoFormat format,
    FramesPerSecond fps
) const{
    return std::make_unique<CameraVideoSource>(logger, info, resolution, format, fps);
}






CameraVideoSource::~CameraVideoSource(){
    if (!m_capture){
        return;
    }
    try{
        m_logger.log("Stopping Camera...");
    }catch (...){}

//    cout << "Stopping Camera..." << endl;

    run_on_main_thread_and_wait([&]{
        //  Clear before anything else: queued GUI lambdas run on this same
        //  thread, so this happens before (or after, never during) any of them.
        m_frame_state->report_rendered = nullptr;
        m_metaobject.reset();
//        m_camera->stop();
        m_capture.reset();
        m_video_sink.reset();
        m_camera.reset();
    });
}
CameraVideoSource::CameraVideoSource(
    Logger& logger,
    const CameraInfo& info,
    Resolution desired_resolution,
    VideoFormat desired_format,
    FramesPerSecond desired_fps
)
    : VideoSource(logger, true)
    , m_logger(logger)
    , m_frame_state(std::make_shared<FrameState>(logger))
    , m_snapshot_manager(logger, m_frame_state->cache, []() -> bool{
        return GlobalSettings::instance().VIDEO_PIPELINE->FORCE_FULL_COLOR_RANGE;
    })
{
    if (!info){
        return;
    }
    m_logger.log("Starting Camera: Backend = CameraQt6QVideoSink");

    run_on_main_thread_and_wait([&]{
        init(info, desired_resolution, desired_format, desired_fps);
    });
}
void CameraVideoSource::init(
    const CameraInfo& info,
    Resolution desired_resolution,
    VideoFormat desired_format,
    FramesPerSecond desired_fps
){
    m_metaobject.reset(new QObject());

    auto cameras = QMediaDevices::videoInputs();
    const QCameraDevice* device = nullptr;
    for (const auto& camera : cameras){
        if (camera.id().toStdString() == info.device_name()){
            device = &camera;
            break;
        }
    }
    if (device == nullptr){
        m_logger.log("Camera not found: " + info.device_name(), COLOR_RED);
        return;
    }

    QCameraFormat format = build_format_set(
        m_logger,
        m_formats,
        *device,
        desired_resolution,
        desired_format,
        desired_fps
    );
    if (format.isNull()){
        return;
    }

    get_format(format, m_resolution, m_format, m_fps);
    m_logger.log(
        "Resolution: " + m_resolution.to_string() +
        ", Format: " + VideoFormat_database().find(m_format)->display +
        ", FPS: " + std::to_string(m_fps)
    );

    m_camera.reset(new QCamera(*device));
    m_camera->setCameraFormat(format);
    m_camera->connect(
        m_camera.get(), &QCamera::errorOccurred,
        m_camera.get(), [this](){
            if (m_camera->error() == QCamera::NoError){
                return;
            }
            m_logger.log("QCamera error: " + m_camera->errorString().toStdString(), COLOR_RED);
        }
    );
    m_camera->start();
    m_video_sink.reset(new QVideoSink());
    m_capture.reset(new QMediaCaptureSession());
    m_capture->setCamera(m_camera.get());
    m_capture->setVideoSink(m_video_sink.get());

#if 0
    connect(m_camera.get(), &QCamera::errorOccurred, this, [&](){
        if (m_camera->error() != QCamera::NoError){
            m_logger.log("QCamera error: " + m_camera->errorString().toStdString());
        }
    });
#endif
    //  Direct connection: the handler runs on whichever thread the sink emits
    //  from, which depends on Qt's platform backend (checked in Qt 6.12):
    //    - Windows (Media Foundation): the capture callback thread. The next
    //      frame is only requested after the emit returns, so a slow handler
    //      backpressures the camera.
    //    - Linux (GStreamer): the thread that created the sink, which is the
    //      GUI thread here. Qt queues every frame until that thread gets to
    //      it, so a busy GUI thread delays each frame's timestamp and its
    //      arrival in the snapshot cache, and the queue grows meanwhile.
    //  Either way, keep it fast.
    m_metaobject->connect(
        m_video_sink.get(), &QVideoSink::videoFrameChanged,
        m_camera.get(), [&](const QVideoFrame& frame){
            if (!m_duplicate_filter.accept(frame)){
                return;
            }
            std::shared_ptr<const VideoFrame> video_frame = std::make_shared<QtVideoFrame>(current_time(), frame);
            m_frame_state->cache.push_frame(video_frame);
            report_source_frame(std::move(video_frame));
        },
        Qt::DirectConnection
    );
}


QWidget* CameraVideoSource::make_display_QtWidget(QWidget* parent){
    CameraVideoDisplay* display = new CameraVideoDisplay(parent);

    QObject* root = display->rootObject();
    if (root == nullptr){
        m_logger.log("make_display_QtWidget(): display->rootObject() == nullptr", COLOR_RED);
        return display;
    }

    QObject* vo = root->findChild<QObject*>("videoOutput");
    if (vo == nullptr){
        m_logger.log("make_display_QtWidget(): videoOutput == nullptr", COLOR_RED);
        return display;
    }

    QVideoSink* qml_sink = vo->property("videoSink").value<QVideoSink*>();
    if (qml_sink == nullptr){
        m_logger.log("make_display_QtWidget(): videoSink == nullptr", COLOR_RED);
        return display;
    }

    m_metaobject->disconnect();
    //  Direct connection: runs on whichever thread the sink emits from, so we
    //  don't add our own queue onto the GUI thread while waiting for the display
    //  to catch up. The hop to the QML sink below must stay queued because the
    //  QML sink belongs to the GUI thread.
    std::shared_ptr<FrameState> frame_state = m_frame_state;
    frame_state->report_rendered = [this](WallClock timestamp){
        report_rendered_frame(timestamp);
    };
    m_metaobject->connect(
        m_video_sink.get(), &QVideoSink::videoFrameChanged,
        qml_sink, [qml_sink, frame_state](const QVideoFrame& frame){
            (void)frame; //  The queued handler renders the newest cached frame instead.

            //  Single slot, no CAS: skip when a delivery is already pending
            //  (posted != consumed). Both counters only ever go up by 1 per
            //  event, so the comparison is wrap-safe. The queued handler pulls
            //  the newest frame from the cache, so at most one event is in
            //  flight and it holds no frame data; a GUI stall can't pile up
            //  events or replay a backlog.
            size_t posted = frame_state->posted_count.load(std::memory_order_acquire);
            if (posted != frame_state->consumed_count.load(std::memory_order_acquire)){
                return;
            }
            frame_state->posted_count.store(posted + 1, std::memory_order_release);

            bool posted_ok = QMetaObject::invokeMethod(qml_sink, [qml_sink, frame_state](){
                size_t consumed = frame_state->consumed_count.load(std::memory_order_acquire);
                frame_state->consumed_count.store(consumed + 1, std::memory_order_release);

                std::shared_ptr<const VideoFrame> latest;
                WallClock timestamp;
                uint64_t latest_seqnum = frame_state->cache.get_latest(latest, timestamp);

                //  While catching up, several queued events may carry the same
                //  newest frame; only render and report when it changed.
                if (static_cast<size_t>(latest_seqnum) == frame_state->last_rendered_seqnum){
                    return;
                }
                frame_state->last_rendered_seqnum = static_cast<size_t>(latest_seqnum);

                const QVideoFrame* qt_frame = latest ? to_QVideoFrame(*latest) : nullptr;
                if (qt_frame == nullptr){
                    return;
                }
                qml_sink->setVideoFrame(*qt_frame);
                frame_state->report_rendered(current_time());
            }, Qt::QueuedConnection);
            if (!posted_ok){
                frame_state->posted_count.store(posted, std::memory_order_release);
            }
        },
        Qt::DirectConnection
    );

    return display;
}





CameraVideoDisplay::~CameraVideoDisplay(){
}
CameraVideoDisplay::CameraVideoDisplay(QWidget* parent)
    : QQuickWidget(parent)
    , m_sanitizer("CameraVideoDisplay")
{
    this->setMinimumSize(80, 45);
    this->setResizeMode(QQuickWidget::SizeRootObjectToView);
    this->setFocusPolicy(Qt::NoFocus);

    QString qml = QStringLiteral(
        "import QtQuick\n"
        "import QtMultimedia\n"
        "Rectangle {\n"
        "    color: \"black\"\n"
        "    VideoOutput {\n"
        "        id: videoOutput\n"
        "        anchors.fill: parent\n"
        "        objectName: \"videoOutput\"\n"
        "        fillMode: VideoOutput.PreserveAspectFit\n"
        "    }\n"
        "}\n"
    );

    //  Load the QML from memory via a data URL, instead of writing a temporary file.
    //  The QML engine reads the base64 payload directly; nothing touches the disk.
    const QByteArray base64 = qml.toUtf8().toBase64();
    this->setSource(QUrl(QStringLiteral("data:text/qml;base64,") + QString::fromLatin1(base64)));
}














}
}
