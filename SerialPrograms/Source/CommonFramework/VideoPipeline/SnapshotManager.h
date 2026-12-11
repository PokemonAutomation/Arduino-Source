/*  Snapshot Manager
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_SnapshotManager_H
#define PokemonAutomation_VideoPipeline_SnapshotManager_H

#include <functional>
#include <map>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/Tools/StatAccumulator.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "VideoFrameCache.h"

namespace PokemonAutomation{

class AsyncTask;

class SnapshotManager{
public:
    ~SnapshotManager();
    //  "force_full_range" is called for every conversion.
    SnapshotManager(Logger& logger, VideoFrameCache& cache, std::function<bool()> force_full_range);

public:
    VideoSnapshot snapshot_latest_blocking();
    VideoSnapshot snapshot_recent_nonblocking(WallClock min_time);

private:
    VideoSnapshot convert(std::shared_ptr<const VideoFrame> frame, WallClock timestamp) noexcept;
    void convert(uint64_t seqnum, std::shared_ptr<const VideoFrame> frame, WallClock timestamp) noexcept;
    bool try_dispatch_conversion(uint64_t seqnum, std::shared_ptr<const VideoFrame> frame, WallClock timestamp) noexcept;
    void dispatch_conversion(uint64_t seqnum, std::shared_ptr<const VideoFrame> frame, WallClock timestamp) noexcept;

    bool push_new_screenshot(uint64_t seqnum, VideoSnapshot snapshot);

    struct ObjectsToGC{
        std::vector<AsyncTask> tasks_to_free;
        std::vector<VideoSnapshot> snapshots_to_free;

        void destroy_now();
    };
    ObjectsToGC cleanup();

private:
    Logger& m_logger;
    VideoFrameCache& m_cache;
    std::function<bool()> m_force_full_range;

    Mutex m_lock;
    ConditionVariable m_cv;

    std::map<uint64_t, AsyncTask> m_pending_conversions;
    bool m_queued_convert = false;

    //  Keep an archive of older snapshots. The idea here is that we don't want
    //  snapshots to be destroyed in other places (such as the video pivot)
    //  because it's expensive. So instead, we keep a reference here which we
    //  will periodically clear out on the conversion threads.
    std::map<uint64_t, VideoSnapshot> m_converted_snapshot_archive;

    SpinLock m_stats_lock;
    PeriodicStatsReporterI32 m_stats_conversion;
};





}
#endif
