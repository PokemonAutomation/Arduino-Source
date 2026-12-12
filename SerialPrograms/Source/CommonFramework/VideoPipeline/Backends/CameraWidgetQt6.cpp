/*  Camera Widget (Qt6)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QCamera>
#include <QPainter>
#include <QVideoSink>
#include "Common/Qt/Redispatch.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "VideoFrameQt.h"
#include "QFormatAggregator.h"
#include "MediaServicesQt6.h"
#include "CameraWidgetQt6.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace CameraQt6QVideoSink{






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
    return std::make_unique<CameraVideoSource>(logger, m_display, info, resolution, format, fps);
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
        m_metaobject.reset();
//        m_camera->stop();
        m_capture.reset();
        m_video_sink.reset();
        m_camera.reset();
    });
}
CameraVideoSource::CameraVideoSource(
    Logger& logger,
    Display display,
    const CameraInfo& info,
    Resolution desired_resolution,
    VideoFormat desired_format,
    FramesPerSecond desired_fps
)
    : VideoSource(logger, true)
    , m_logger(logger)
    , m_display(display)
    , m_last_frame(logger)
    , m_snapshot_manager(logger, m_last_frame, []() -> bool{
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
    //  Direct connection: the handler runs on the sink's emit thread (the
    //  camera's streaming thread) and backpressures it. Keep it fast: while it
    //  is running, frames older than the upstream ring are dropped.
    m_metaobject->connect(
        m_video_sink.get(), &QVideoSink::videoFrameChanged,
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
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    if (m_display == Display::GPU){
        return new CameraVideoRhiDisplay(parent, *this);
    }
#else
    (void)m_display;    //  The GPU display needs Qt 6.7.
#endif
    return new CameraVideoDisplay(parent, *this);
}





CameraVideoDisplay::~CameraVideoDisplay(){
    m_source.remove_source_frame_listener(*this);
}
CameraVideoDisplay::CameraVideoDisplay(QWidget* parent, CameraVideoSource& source)
    : QWidget(parent)
    , m_source(source)
{
    source.add_source_frame_listener(*this);
}
//  on_frame() runs on the camera's frame delivery thread (the sink emits there
//  and the connection is direct), so it must not touch widget state. It queues
//  at most one repaint on the GUI thread; paintEvent() then pulls the latest
//  frame from the source's spinlock-protected cache.
void CameraVideoDisplay::on_frame(std::shared_ptr<const VideoFrame> frame){
    (void)frame;

    //  Single slot, no CAS: skip when a repaint is already pending
    //  (posted != consumed). Both counters only ever go up by 1 per queued
    //  repaint, each advanced only by its owning thread, so the comparison
    //  is wrap-safe. At most one repaint is ever queued; the handler pulls
    //  the newest frame from the source's cache, so a GUI stall can't pile
    //  up events or replay a backlog.
    size_t posted = m_posted_count.load(std::memory_order_acquire);
    if (posted != m_consumed_count.load(std::memory_order_acquire)){
        return;
    }
    m_posted_count.store(posted + 1, std::memory_order_release);
    //  Queued events posted to this object are dropped when it's destroyed, so
    //  the callback can't outlive the widget.
    if (!QMetaObject::invokeMethod(this, [this](){
            size_t consumed = m_consumed_count.load(std::memory_order_acquire);
            m_consumed_count.store(consumed + 1, std::memory_order_release);
            this->update();
        }, Qt::QueuedConnection)){
        m_posted_count.store(posted, std::memory_order_release);
    }
}
void CameraVideoDisplay::paintEvent(QPaintEvent* event){
    QWidget::paintEvent(event);

    //  Qt drives this explicitly (expose, resize, the queued repaint above), so
    //  always paint; the frame counter is updated by the queued handler.
    std::shared_ptr<const VideoFrame> latest;
    WallClock timestamp;
    m_source.m_last_frame.get_latest(latest, timestamp);
    const QVideoFrame* qt_frame = latest ? to_QVideoFrame(*latest) : nullptr;
    if (qt_frame == nullptr || !qt_frame->isValid()){
        return;
    }
    QVideoFrame frame = *qt_frame;

    QRect rect(0, 0, this->width(), this->height());
    QVideoFrame::PaintOptions options;
    QPainter painter(this);

    frame.paint(&painter, rect, options);
    m_source.report_rendered_frame(current_time());
}


#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
CameraVideoRhiDisplay::~CameraVideoRhiDisplay(){
    m_source.remove_source_frame_listener(*this);
}
CameraVideoRhiDisplay::CameraVideoRhiDisplay(QWidget* parent, CameraVideoSource& source)
    : VideoFrameRhiWidget(parent)
    , m_source(source)
{
    source.add_source_frame_listener(*this);
}
void CameraVideoRhiDisplay::on_frame(std::shared_ptr<const VideoFrame> frame){
    this->set_frame(std::move(frame));
}
void CameraVideoRhiDisplay::on_frame_rendered(){
    m_source.report_rendered_frame(current_time());
}
#endif



















}
}
