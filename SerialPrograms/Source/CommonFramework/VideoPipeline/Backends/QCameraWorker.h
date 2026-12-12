/*  QCameraWorker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Owns a QCamera + QMediaCaptureSession + QVideoSink on a dedicated Qt thread,
 *  in the same manner as the old QCameraThread.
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
 *  The camera must be constructed, started and destroyed on the thread whose
 *  event loop runs here; all callbacks run on that thread (or on the capture
 *  callback thread on Windows) and must not touch GUI objects.
 */

#ifndef PokemonAutomation_VideoPipeline_QCameraWorker_H
#define PokemonAutomation_VideoPipeline_QCameraWorker_H

#include <QThread>
#include <QCamera>
#include <QMediaCaptureSession>
#include <QVideoSink>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

namespace PokemonAutomation{


class QCameraWorker : public QThread{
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
        : m_device(std::move(device))
        , m_format(std::move(format))
        , m_on_frame(std::move(on_frame))
        , m_on_error(std::move(on_error))
    {
        start();

        std::unique_lock<std::mutex> lg(m_lock);
        m_cv.wait(lg, [this]{ return m_ready; });
    }
    virtual ~QCameraWorker(){
        //  run() destroys the camera, session and sink on this thread before
        //  the thread exits, so no Qt object outlives the worker.
        quit();
        wait();
    }

    QVideoSink* video_sink() const{
        return m_video_sink.get();
    }

private:
    virtual void run() override{
        m_camera.reset(new QCamera(m_device));
        m_camera->setCameraFormat(m_format);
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
            m_camera.get(), m_on_frame,
            Qt::DirectConnection
        );

        m_camera->start();

        {
            std::lock_guard<std::mutex> lg(m_lock);
            m_ready = true;
        }
        m_cv.notify_all();

        exec();

        //  Destroyed here, on this thread: camera, session and sink.
        m_camera.reset();
        m_capture.reset();
        m_video_sink.reset();
    }

private:
    QCameraDevice m_device;
    QCameraFormat m_format;
    FrameHandler m_on_frame;
    ErrorHandler m_on_error;

    //  Owned and destroyed on this thread inside run(). Read via video_sink()
    //  after the constructor returns; the pointer itself is stable.
    std::unique_ptr<QCamera> m_camera;
    std::unique_ptr<QMediaCaptureSession> m_capture;
    std::unique_ptr<QVideoSink> m_video_sink;

    std::mutex m_lock;
    std::condition_variable m_cv;
    bool m_ready = false;
};




}
#endif