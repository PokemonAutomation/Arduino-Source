/*  Camera Widget (Qt6.5)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QCamera>
#include <QVideoSink>
#include "Common/Qt/Redispatch.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "VideoFrameQt.h"
#include "QFormatAggregator.h"
#include "MediaServicesQt6.h"
#include "CameraWidgetQt6.5.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace CameraQt65QMediaCaptureSession{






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
    global_logger_tagged().log(
        "Error: No such camera for CameraInfo: " + info.device_name(),
        COLOR_RED
    );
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
    if (!m_capture_session){
        return;
    }
    try{
        m_logger.log("Stopping Camera...");
    }catch (...){}

    run_on_main_thread_and_wait([&]{
//        m_camera->stop();
        m_capture_session.reset();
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
    , m_last_frame(logger)
    , m_snapshot_manager(logger, m_last_frame, []() -> bool{
        return GlobalSettings::instance().VIDEO_PIPELINE->FORCE_FULL_COLOR_RANGE;
    })
{
//    cout << "desired_resolution = " << desired_resolution.width << " x " << desired_resolution.height << endl;
//    cout << "desired_fps = " << desired_fps << endl;

    if (!info){
        return;
    }
    m_logger.log("Starting Camera: Backend = CameraQt65QMediaCaptureSession");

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
    m_logger.log("Camera: " + device->description().toStdString());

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

    m_capture_session.reset(new QMediaCaptureSession());
    m_capture_session->setCamera(m_camera.get());

#if 0
    connect(m_camera.get(), &QCamera::errorOccurred, this, [&](){
        if (m_camera->error() == QCamera::NoError){
            return;
        }
        m_logger.log("QCamera error: " + m_camera->errorString().toStdString(), COLOR_RED);
    });

    m_camera->start();
#endif
}


void CameraVideoSource::set_video_output(QGraphicsVideoItem& item){
    if (m_capture_session == nullptr){
        return;
    }
    if (m_capture_session->videoSink() == item.videoSink()){
        return;
    }
    m_capture_session->setVideoOutput(&item);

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
        item.videoSink(), &QVideoSink::videoFrameChanged,
        m_camera.get(), [&](const QVideoFrame& frame){
            if (!m_duplicate_filter.accept(frame)){
                return;
            }
            std::shared_ptr<const VideoFrame> video_frame = std::make_shared<QtVideoFrame>(current_time(), frame);
            m_last_frame.push_frame(video_frame);
            report_source_frame(std::move(video_frame));
        },
        Qt::DirectConnection
    );
}






QWidget* CameraVideoSource::make_display_QtWidget(QWidget* parent){
    return new CameraVideoDisplay(parent, *this);
}








CameraVideoDisplay::CameraVideoDisplay(QWidget* parent, CameraVideoSource& source)
    : QWidget(parent)
    , m_source(source)
    , m_view(new StaticQGraphicsView(this))
    , m_sanitizer("CameraVideoDisplay")
{
    this->setMinimumSize(80, 45);
    m_view->setFixedSize(this->size());
    m_view->setScene(&m_scene);
    m_video.setSize(this->size());
    m_scene.setSceneRect(QRectF(QPointF(0, 0), this->size()));
    m_scene.addItem(&m_video);
    source.set_video_output(m_video);

    connect(
        &m_scene, &QGraphicsScene::changed,
        this, [&](const QList<QRectF>&){
            auto scope_check = m_sanitizer.check_scope();
            m_source.report_rendered_frame(current_time());
        }
    );
}
void CameraVideoDisplay::resizeEvent(QResizeEvent* event){
    auto scope_check = m_sanitizer.check_scope();
    m_view->setFixedSize(this->size());
    m_scene.setSceneRect(QRectF(QPointF(0, 0), this->size()));
    m_video.setSize(this->size());
}















}
}
