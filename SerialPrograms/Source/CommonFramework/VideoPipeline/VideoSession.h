/*  Video Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoSession_H
#define PokemonAutomation_VideoPipeline_VideoSession_H

#include <memory>
#include <deque>
#include "Common/Cpp/EventRateTracker.h"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "Common/Cpp/Concurrency/Watchdog.h"
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "VideoSourceOption.h"
#include "VideoSource.h"

namespace PokemonAutomation{


class VideoSession
    : public VideoFeed  //  interface class the automation programs have access to query video snapshots
                        //  and reset the video source
    , private VideoFrameListener //  listens to incoming frames from video source
    , private VideoSource::RenderedFrameListener //  listens to frames rendered to the screen.
    , private WatchdogCallback
{
public:
    //  other classes can inherit this struct to react to state changes in the VideoSession.
    //  You need to call VideoSession::add_state_listener() to add other classes as listeners
    //  and remove them by VideoSession::remove_state_listener() when they are no longer needed.
    //  When a state change happens, VideoSession will call the corresponding callback functions
    //  in the StateListener.
    struct StateListener{
        //  Called whenever the video source is initialized or reset.
        //  This also includes when the video resolution is changed as we need to rebuild the video
        //  source with the new resolution.
        virtual void post_startup(VideoSource* source){}

        //  Sent before the video source resets or shuts down. Listeners should drop their
        //  references to the internal video source before returning.
        //  This also includes when the video resolution is changed as we need to rebuild the video
        //  source with the new resolution.
        virtual void pre_shutdown(){}
        //  Currently not called by VideoSession yet.
        virtual void post_shutdown(){}
        //  Currently not called by VideoSession yet.
        virtual void pre_resolution_change(Resolution resolution){}
        //  Currently not called by VideoSession yet.
        virtual void post_resolution_change(Resolution resolution){}
    };

    //  Add a state listener for it to react to state changes in the VideoSession.
    //  When a state change happens, VideoSession will call the corresponding callback functions
    //  in the StateListener.
    void add_state_listener(StateListener& listener);
    //  Remove the state listener.
    void remove_state_listener(StateListener& listener);

    bool try_remove_state_listener(StateListener& listener);

    //  Implements VideoFeed::add_frame_listener().
    //  Add a VideoFrameListener for it to react to incoming frames in the video source.
    //  Whenever the video source sends a frame, VideoSession will call the callback functions
    //  in added listeners.
    virtual void add_frame_listener(VideoFrameListener& listener) override;
    //  Implements VideoFeed::remove_frame_listener().
    //  Remove the frame listener.
    virtual void remove_frame_listener(VideoFrameListener& listener) override;


public:
    bool try_shutdown() noexcept;
    ~VideoSession();
    VideoSession(
        Logger& logger,
        const std::shared_ptr<const VideoSourceDescriptor>& descriptor
    );

    Logger& logger(){
        return m_logger;
    }

    //  Current video source descriptor.
    //  This function is thread-safe. It has a lock to prevent concurrent calls
    //  of other VideoSession functions.
    std::shared_ptr<const VideoSourceDescriptor> descriptor() const;

    //  Warning, not thread-safe with any source changes.
    VideoSource* current_source(){
        return m_video_source.get();
    }

    //  Return current resolution.
    //  This function is thread-safe. It has a lock to prevent concurrent calls
    //  of other VideoSession functions.
    void current_stream_format(
        Resolution& resolution,
        VideoFormat& format,
        FramesPerSecond& fps
    );
    Resolution current_resolution();
#if 0
    VideoFormat current_format();
    FramesPerSecond current_fps();
#endif

    //  Return supported formats.
    //  This function is thread-safe. It has a lock to prevent concurrent calls
    //  of other VideoSession functions.
    VideoFormatSet supported_formats() const;

    //  Implements VideoFeed::snapshot() to provide a snapshot from the current video stream.
    //  It will wait for a latest snapshot, blocking the current thread to wait for it.
    //  This function is thread-safe. It has a lock to prevent concurrent calls
    //  of other VideoSession functions.
    virtual VideoSnapshot snapshot_latest_blocking() override;
    //  Implements VideoFeed::snapshot_recent_nonblocking() to provide a snapshot from the
    //  current video stream.
    //  It will use the most recent available frame, therefore non-blocking.
    //  This function is thread-safe. It has a lock to prevent concurrent calls
    //  of other VideoSession functions.
    virtual VideoSnapshot snapshot_recent_nonblocking(WallClock min_time) override;

    //  Implements VideoFeed::fps_source().
    //  Returns the currently measured frames/second for the video source.
    //  Use this for diagnostic purposes.
    //  This function is thread-safe. It has a lock to prevent concurrent fps calls.
    virtual double fps_source() const override;
    //  Implements VideoFeed::fps_display().
    //  Returns the currently measured frames/second for the video display thread.
    //  Use this for diagnostic purposes.
    //  This function is thread-safe. It has a lock to prevent concurrent fps calls.
    virtual double fps_display() const override;


public:
    //  Get current video source option
    void save(VideoSourceOption& option) const;

    //  Set a new video source. This will close the old video source.
    //  This equals to calling VideoSession::set_source(option.descriptor()).
    //  Change of video source and resolution will be reflected on the internal
    //  referenced video source option (aka the VideoSourceOption passed to the
    //  VideoSession constructor).
    //  The change is dispatched to the Qt main thread to execute.
    void load(const VideoSourceOption& option);

    //  Implements VideoFeed::reset().
    //  Reset the current video source. This equals to close the old video source
    //  and reopen it.
    //  This may also change the internal referenced video source option (aka the
    //  VideoSourceOption passed to the VideoSession constructor).
    //  The change is dispatched to the Qt main thread to execute.
    virtual void reset() override;

    //  Set a new video source. This will close the old video source.
    //  Change of video source and resolution will be reflected on the internal
    //  referenced video source option (aka the VideoSourceOption passed to the
    //  VideoSession constructor).
    //  The change is dispatched to the Qt main thread to execute.
    void set_source(
        const std::shared_ptr<const VideoSourceDescriptor>& device,
        Resolution resolution = {},
        VideoFormat format = VideoFormat::OTHER,
        size_t fps = 0
    );

    //  Change video resolution.
    //  This will trigger a video source reset.
    //  Change of resolution will be reflected on the internal referenced video
    //  source option (aka the VideoSourceOption passed to the VideoSession
    //  constructor).
    //  The change is dispatched to the Qt main thread to execute.
    void set_resolution(Resolution resolution);

    //  Change video format.
    //  This will trigger a video source reset.
    //  Change of format will be reflected on the internal referenced video
    //  source option (aka the VideoSourceOption passed to the VideoSession
    //  constructor).
    //  The change is dispatched to the Qt main thread to execute.
    void set_format(VideoFormat format, size_t fps);


private:
    virtual void on_watchdog_timeout() override;

    //  Overwrites VideoFrameListener::on_frame()
    //  When this function is called, the VideoSession will update its internal fps record
    //  and call frame listeners added by VideoSession::add_frame_listener().
    //  This function is thread-safe as it has a lock to prevent concurrent fps calls.
    //  Note the lock does not protect the other frame listeners added by
    //  VideoSession::add_frame_listener().
    virtual void on_frame(std::shared_ptr<const VideoFrame> frame) override;
    //  Overwrites VideoSource::RenderedFrameListener::on_rendered_frame()
    //  This function is called when the video source finds a new rendered frame so
    //  VideoSession can update its internal fps record.
    //  This function is thread-safe as it has a lock to prevent concurrent fps calls.
    virtual void on_rendered_frame(WallClock timestamp) override;


private:
    enum CommandType{
        RESET,
        SET_SOURCE,
        SET_RESOLUTION,
        SET_FORMAT,
    };
    struct Command{
        CommandType command_type;
        std::shared_ptr<const VideoSourceDescriptor> device;
        Resolution resolution;
        VideoFormat format;
        size_t fps;
    };
    void run_commands();
    //  Self-chaining task that drains m_queued_commands. Dispatched by
    //  enqueue_command() when no task is active; it keeps draining until the
    //  queue is empty and then exits, so it does not hog a pool thread.
    void command_task();
    //  Enqueue a command and start the command task if one is not already
    //  running. The enqueue and the active-flag check happen together under
    //  m_queue_lock, and the task re-checks the queue after clearing the flag,
    //  so a command can never be stranded between "task decided to exit" and
    //  "enqueue decided not to dispatch".
    void enqueue_command(Command command);

    void internal_reset();
    void internal_set_source(
        const std::shared_ptr<const VideoSourceDescriptor>& device,
        Resolution resolution,
        VideoFormat format,
        FramesPerSecond fps
    );
    void internal_set_resolution(Resolution resolution);
    void internal_set_format(VideoFormat format, FramesPerSecond fps);


private:
    mutable SpinLock m_reset_lock;
    mutable SpinLock m_state_lock;
//    bool m_shutting_down = false;

    Logger& m_logger;
    VideoSourceOption m_option;

    //  Guards m_option (the serialized configuration state). Short-duration lock:
    //  held only over individual m_option reads/writes, never across listener
    //  callbacks or make_VideoSource() calls, and never at the same time as
    //  m_state_lock (which guards the live video source). SpinLockMRSW is not
    //  reentrant.
    mutable SpinLockMRSW m_option_lock;

    mutable SpinLock m_fps_lock;
    EventRateTracker m_fps_tracker_source;
    EventRateTracker m_fps_tracker_rendered;

    std::shared_ptr<const VideoSourceDescriptor> m_descriptor;
    std::unique_ptr<VideoSource> m_video_source;

    //  We need to queue up all reset commands and run them on the main thread.
    //  This is needed to prevent re-entrant calls from event processing.
    SpinLock m_queue_lock;
    std::deque<Command> m_queued_commands;

    //  Command-task lifecycle. m_command_task_active means "a command task is
    //  running" and is read/written under m_queue_lock (see enqueue_command /
    //  command_task). m_command_task is the dispatch handle; the destructor
    //  waits on it so the task (which captures `this`) never outlives us.
    bool m_command_task_active = false;
    AsyncTask m_command_task;

    ListenerSet<StateListener> m_state_listeners;
    ListenerSet<VideoFrameListener> m_frame_listeners;

    LifetimeSanitizer m_sanitizer;
};




}
#endif
