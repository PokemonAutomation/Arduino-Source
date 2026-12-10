/*  Video Frame Buffer Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A singleton that hands out `ImageRGB32`s backed by a `MemoryPool`, one pool
 *  per resolution. `make()` looks the resolution up in `m_buffer_cache` and
 *  takes a buffer from its pool; the returned `ImageRGB32` gives the buffer back
 *  to the pool when it is destroyed, so steady-state frames reuse the same blocks
 *  instead of allocating a new one each frame.
 *
 *  The cache is also a `PeriodicRunner::Runnable`. About once a minute it prunes
 *  every pool down to twice the peak of the last minute, with at least half the
 *  pool's current size, so unused pools decay with a 60-second half-life and a
 *  resolution that stops being used eventually holds no blocks at all.
 *
 *  `MemoryPool` is not synchronized, so the mutex guards `make()`, the freer
 *  that returns a buffer, and `run()`.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoFrameBufferCache_H
#define PokemonAutomation_VideoPipeline_VideoFrameBufferCache_H

#include <chrono>
#include <map>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/PeriodicRunner.h"
#include "Common/Cpp/Containers/MemoryPool.h"
#include "Common/Cpp/ImageResolution.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"

namespace PokemonAutomation{



class VideoFrameBufferCache : public PeriodicRunner::Runnable{
public:
    static VideoFrameBufferCache& instance();

    //  Returns an `ImageRGB32` of `resolution` whose pixels live in a buffer
    //  taken from that resolution's pool. The buffer goes back to the pool when
    //  the returned image is destroyed.
    ImageRGB32 make(Resolution resolution);

    //  `PeriodicRunner::Runnable`: prune the pools toward their recent usage.
    //  Runs on the periodic runner's thread. Returns without doing anything
    //  unless at least `PRUNE_PERIOD` has passed since the last prune.
    void run() noexcept override;

private:
    ~VideoFrameBufferCache();
    VideoFrameBufferCache(const VideoFrameBufferCache&) = delete;
    void operator=(const VideoFrameBufferCache&) = delete;

    VideoFrameBufferCache();

    //  The most blocks a single pool holds while they are not live. Grows past
    //  this only while more blocks are live, and trims back down to it.
    static constexpr size_t MAX_ALLOCATIONS = 16;
    //  Prune at most this often; `run()` returns early if less has passed.
    static constexpr std::chrono::seconds PRUNE_PERIOD{60};

private:
    Mutex m_lock;
    std::map<Resolution, MemoryPool> m_buffer_cache;
    //  When the last prune ran, for the "less than PRUNE_PERIOD has passed" guard.
    WallClock m_last_prune;
};



}
#endif
