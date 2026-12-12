/*  QCameraWorker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Owns a QCamera + QMediaCaptureSession + QVideoSink on a Qt event thread
 *  from the global Qt event thread pool, in the same manner as the old
 *  QCameraThread.
 *
 *  Why: the thread a QVideoSink emits videoFrameChanged on depends on Qt's
 *  platform backend. On Windows (Media Foundation) it is the capture callback
 *  thread; on Linux it is the thread that created the sink. When the sink was
 *  created on the GUI thread, every frame on Linux had to be queued onto the
 *  GUI thread before the frame handler ran, stalling the UI during busy periods
 *  and letting Qt's internal queue grow. Constructing the whole capture stack
 *  here moves that delivery off the GUI thread on every platform: the direct
 *  frame handler runs on this thread (Linux) or on the capture callback thread
 *  (Windows), and frames reach the GUI thread only where the consumer
 *  explicitly queues them, like a display repaint or a QML video sink.
 *
 *  The camera, capture session and sink are constructed, started and destroyed
 *  on the pool's event thread; all callbacks run on that thread (or on the
 *  capture callback thread on Windows) and must not touch GUI objects.
 */

#ifndef PokemonAutomation_VideoPipeline_QCameraWorker_H
#define PokemonAutomation_VideoPipeline_QCameraWorker_H

#include <QObject>
#include <QCamera>
#include <QMediaCaptureSession>
#include <QVideoSink>
#include <atomic>
#include <functional>
#include "Common/Qt/GlobalThreadPoolsQt.h"

namespace PokemonAutomation{


class QCameraWorker{
public:
    //  Runs on the event thread (Linux) or the capture callback thread
    //  (Windows). Must be fast and must not touch GUI objects.
    using FrameHandler = std::function<void(const QVideoFrame&)>;
    //  Runs on the event thread.
    using ErrorHandler = std::function<void(QCamera::Error error, const QString& error_string)>;

    QCameraWorker(
        QCameraDevice device,
        QCameraFormat format,
        FrameHandler on_frame,
        ErrorHandler on_error
    )
        : m_device(std::move(device))
        , m_format(std::move(format))
        , m_on_frame(std::move(on_frame))
        , m_on_error(std::move(on_error))
    {
        //  Builds the object on an event thread of the pool, which then owns
        //  the camera, capture session and video sink.
        m_object = static_cast<CameraObject*>(
            GlobalThreadPools::qt_event_threadpool().add_object(
                [this]{ return make_object(); }
            )
        );
    }
    QCameraWorker(const QCameraWorker&) = delete;
    QCameraWorker& operator=(const QCameraWorker&) = delete;

    virtual ~QCameraWorker(){
        //  Destroys the object on its own event thread, which stops the camera,
        //  capture session and video sink there.
        GlobalThreadPools::qt_event_threadpool().remove_object(m_object);
    }

    //  Call before tearing down the source: frames that arrive afterwards are
    //  skipped instead of calling the frame handler, so a source being
    //  destroyed does not keep its handlers running. The handler that is
    //  already running when this is called still finishes first; removal of
    //  the object waits for it.
    void request_stop(){
        m_object->stop_frames();
    }

    QVideoSink* video_sink() const{
        return m_object->video_sink();
    }

private:
    //  Lives on the pool's event thread: constructed by make_object() there and
    //  destroyed there by remove_object().
    class CameraObject : public QObject{
    public:
        CameraObject(
            QCameraDevice device,
            QCameraFormat format,
            FrameHandler on_frame,
            ErrorHandler on_error
        )
            : m_on_frame(std::move(on_frame))
            , m_on_error(std::move(on_error))
        {
            m_camera.reset(new QCamera(std::move(device)));
            m_camera->setCameraFormat(std::move(format));
            m_capture.reset(new QMediaCaptureSession());
            m_video_sink.reset(new QVideoSink());
            m_capture->setCamera(m_camera.get());
            m_capture->setVideoSink(m_video_sink.get());

            m_camera->connect(
                m_camera.get(), &QCamera::errorOccurred,
                m_camera.get(), [this](){
                    if (m_camera->error() == QCamera::NoError){
                        return;
                    }
                    if (m_on_error){
                        m_on_error(m_camera->error(), m_camera->errorString());
                    }
                }
            );
            //  Direct connection: on Linux the sink emits on this thread, so
            //  this is where the handler runs; on Windows it runs on the
            //  capture callback thread. Either way it is off the GUI thread
            //  and keeps the camera backpressured while it runs.
            m_video_sink->connect(
                m_video_sink.get(), &QVideoSink::videoFrameChanged,
                m_camera.get(), [this](const QVideoFrame& frame){
                    if (m_stopping.load(std::memory_order_acquire)){
                        return;
                    }
                    if (m_on_frame){
                        m_on_frame(frame);
                    }
                },
                Qt::DirectConnection
            );

            m_camera->start();
        }
        virtual ~CameraObject(){
            //  Runs on the event thread. Stop handing out frames before
            //  destroying anything.
            stop_frames();
            m_camera.reset();
            m_capture.reset();
            m_video_sink.reset();
        }

        void stop_frames(){
            m_stopping.store(true, std::memory_order_release);
        }
        QVideoSink* video_sink(){
            return m_video_sink.get();
        }

    private:
        FrameHandler m_on_frame;
        ErrorHandler m_on_error;
        std::atomic<bool> m_stopping{false};

        std::unique_ptr<QCamera> m_camera;
        std::unique_ptr<QMediaCaptureSession> m_capture;
        std::unique_ptr<QVideoSink> m_video_sink;
    };

    std::unique_ptr<QObject> make_object(){
        return std::make_unique<CameraObject>(m_device, m_format, m_on_frame, m_on_error);
    }

private:
    QCameraDevice m_device;
    QCameraFormat m_format;
    FrameHandler m_on_frame;
    ErrorHandler m_on_error;

    //  Owned by the pool; destroyed on its event thread by the destructor.
    CameraObject* m_object = nullptr;
};




}
#endif