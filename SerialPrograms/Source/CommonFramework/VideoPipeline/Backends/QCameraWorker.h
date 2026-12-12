/*  QCameraWorker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Owns a QCamera + QMediaCaptureSession + QVideoSink on a Qt event thread
 *  from the global Qt event thread pool, in the same manner as the old
 *  QCameraThread.
 *
 *  This object must be constructed by
 *  GlobalThreadPools::qt_event_threadpool().add_object() at the call site,
 *  which runs the constructor on a pool event thread, and destroyed by
 *  remove_object(), which runs the destructor on that same thread. The
 *  camera, capture session and video sink are created, started and destroyed
 *  there.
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
 *  All callbacks run on this thread (or on the capture callback thread on
 *  Windows) and must not touch GUI objects. request_stop() may be called from
 *  any thread; it makes delivery skip the frame handler while the owner is
 *  being torn down.
 */

#ifndef PokemonAutomation_VideoPipeline_QCameraWorker_H
#define PokemonAutomation_VideoPipeline_QCameraWorker_H

#include <QObject>
#include <QCamera>
#include <QMediaCaptureSession>
#include <QVideoSink>
#include <atomic>
#include <functional>

namespace PokemonAutomation{


class QCameraWorker : public QObject{
public:
    //  Runs on this thread (Linux) or the capture callback thread (Windows).
    //  Must be fast and must not touch GUI objects.
    using FrameHandler = std::function<void(const QVideoFrame&)>;
    //  Runs on this thread.
    using ErrorHandler = std::function<void(QCamera::Error error, const QString& error_string)>;

    QCameraWorker(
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
        //  Direct connection: on Linux the sink emits on this thread, so this
        //  is where the handler runs; on Windows it runs on the capture
        //  callback thread. Either way it is off the GUI thread and keeps the
        //  camera backpressured while it runs.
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
    virtual ~QCameraWorker(){
        //  Runs on the pool event thread. Stop handing out frames before
        //  destroying anything.
        m_stopping.store(true, std::memory_order_release);
        m_camera.reset();
        m_capture.reset();
        m_video_sink.reset();
    }

    //  Call before removing this object: frames that arrive afterwards are
    //  skipped instead of calling the frame handler, so a source being
    //  destroyed does not keep its handlers running. The handler that is
    //  already running when this is called still finishes first; remove_object()
    //  waits for it.
    void request_stop(){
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




}
#endif