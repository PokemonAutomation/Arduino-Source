/*  VideoFrameCache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      A simple cache that stores the last frame from a stream.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoFrameCache_H
#define PokemonAutomation_VideoPipeline_VideoFrameCache_H

#include <memory>
#include "Common/Cpp/Time.h"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "CommonFramework/Tools/StatAccumulator.h"
#include "VideoFrame.h"

//#define PA_PROFILE_VideoFrameCache

namespace PokemonAutomation{



class VideoFrameCache{
public:
    VideoFrameCache(Logger& logger)
#ifdef PA_PROFILE_VideoFrameCache
        : m_logger(logger)
        , m_last_frame_timestamp(WallClock::min())
#else
        : m_last_frame_timestamp(WallClock::min())
#endif
        , m_last_frame_seqnum(0)
#ifdef PA_PROFILE_VideoFrameCache
        , m_stats_lock("VideoFrameCache::push_frame()-Lock", "ms", 1000, std::chrono::seconds(10))
        , m_stats_push_frame("VideoFrameCache::push_frame()-All", "ms", 1000, std::chrono::seconds(10))
#endif
    {}

    uint64_t seqnum() const{
        return m_last_frame_seqnum.load(std::memory_order_relaxed);
    }
    uint64_t get_latest(std::shared_ptr<const VideoFrame>& frame, WallClock& timestamp) const{
        WriteSpinLock lg(m_frame_lock, "VideoFrameCache::get_latest()");
        frame = m_last_frame;
        timestamp = m_last_frame_timestamp;
        return seqnum();
    }

    void push_frame(std::shared_ptr<const VideoFrame> frame){
#ifdef PA_PROFILE_VideoFrameCache
        WallClock time0 = current_time();
#endif

        WriteSpinLock lg(m_frame_lock, "VideoFrameCache::push_frame()");

#ifdef PA_PROFILE_VideoFrameCache
        {
            WallClock time1 = current_time();
            uint32_t microseconds = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(time1 - time0).count();
            m_stats_lock.report_data(m_logger, microseconds);
        }
#endif

        m_last_frame_timestamp = frame->timestamp;
        m_last_frame = std::move(frame);
        uint64_t seqnum = m_last_frame_seqnum.load(std::memory_order_relaxed);
        seqnum++;
        m_last_frame_seqnum.store(seqnum, std::memory_order_relaxed);

#ifdef PA_PROFILE_VideoFrameCache
        {
            WallClock time1 = current_time();
            uint32_t microseconds = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(time1 - time0).count();
            m_stats_push_frame.report_data(m_logger, microseconds);
        }
#endif
    }


private:
#ifdef PA_PROFILE_VideoFrameCache
    Logger& m_logger;
#endif

    mutable SpinLock m_frame_lock;

    std::shared_ptr<const VideoFrame> m_last_frame;
    WallClock m_last_frame_timestamp;
    std::atomic<uint64_t> m_last_frame_seqnum;

#ifdef PA_PROFILE_VideoFrameCache
    PeriodicStatsReporterI32 m_stats_lock;
    PeriodicStatsReporterI32 m_stats_push_frame;
#endif
};







}
#endif
