/*  Camera Widget (SDL3)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      Capture video with SDL3's camera API. The frames are captured on a
 *  thread of our own and Qt is only used to draw them, so the GUI thread
 *  never delays a frame's timestamp or a snapshot. Frames are drawn with QRhi,
 *  so this needs Qt 6.7.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_CameraWidgetSDL_H
#define PokemonAutomation_VideoPipeline_CameraWidgetSDL_H

#include <QtGlobal>

#if defined(PA_SDL) && QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
#define PA_SDL_CAMERA

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <SDL3/SDL_camera.h>
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "CommonFramework/VideoPipeline/CopiedYUVFrame.h"
#include "CommonFramework/VideoPipeline/VideoSource.h"
#include "CommonFramework/VideoPipeline/VideoFrameCache.h"
#include "CommonFramework/VideoPipeline/SnapshotManager.h"
#include "CameraImplementations.h"

namespace PokemonAutomation{
namespace CameraSDL{


class CameraBackend : public PokemonAutomation::CameraBackend{
public:
    virtual ~CameraBackend();

    //  The first call that needs SDL's camera subsystem initializes it, on the GUI thread.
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
    friend class CameraVideoSource;

    //  Initialize the subsystem if it isn't. The backend keeps it until it is destroyed.
    //  Return false, after logging if "verbose", if that failed: the next call tries again.
    bool initialize(bool verbose = true) const;

private:
    mutable std::atomic<bool> m_initialized{false};
};



class CameraVideoSource : public VideoSource{
public:
    virtual ~CameraVideoSource();
    CameraVideoSource(
        const CameraBackend& backend,
        Logger& logger,
        const CameraInfo& info,
        Resolution desired_resolution,
        VideoFormat desired_format,
        FramesPerSecond desired_fps
    );

    virtual Resolution current_resolution() const override{
        std::lock_guard<Mutex> lg(m_mode_lock);
        return m_resolution;
    }
    virtual VideoFormat current_format() const override{
        std::lock_guard<Mutex> lg(m_mode_lock);
        return m_format;
    }
    virtual FramesPerSecond current_fps() const override{
        std::lock_guard<Mutex> lg(m_mode_lock);
        return m_fps;
    }
    //  Only what the camera offered at construction. If it was not there then, this stays empty.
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
    void capture_loop();
    bool wait_for_permission();
    bool camera_connected() const;

    enum class Reopen{ NOT_THERE, FAILED, OPENED };
    //  Look for the camera that was lost and open it again. "verbose" is to log why it failed.
    Reopen reconnect(bool verbose);
    void set_mode(Resolution resolution, VideoFormat format, FramesPerSecond fps);

private:
    Logger& m_logger;

    const CameraBackend& m_backend;

    //  Set by the constructor, then by the capture thread.
    mutable Mutex m_mode_lock;
    Resolution m_resolution;
    VideoFormat m_format = VideoFormat::OTHER;
    FramesPerSecond m_fps = 0;
    //  Only the constructor and the capture thread use this, and not at once.
    bool m_mode_known = false;

    VideoFormatSet m_formats;

    //  Only the capture thread takes buffers from this.
    CopiedYUVFramePool m_frame_pool;

    //  What to start the camera with, and the SDL name of the camera.
    const Resolution m_desired_resolution;
    const VideoFormat m_desired_format;
    const FramesPerSecond m_desired_fps;
    std::string m_sdl_name;
    WallClock m_next_init;
    bool m_init_logged = false;
    //  The camera was there at construction but didn't open: the same failure is not logged again.
    bool m_start_open_failed = false;

    struct CameraCloser{
        void operator()(SDL_Camera* camera) const;
    };
    std::unique_ptr<SDL_Camera, CameraCloser> m_camera;
    std::atomic<bool> m_stopping{false};
    AsyncTask m_thread;

    VideoFrameCache m_last_frame;
    SnapshotManager m_snapshot_manager;
};



}
}
#endif
#endif
