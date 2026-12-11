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
 *  A resolution whose usage does not pay for its pool only keeps blocks while
 *  it is allocating often enough: when a block is returned, the freer keeps it
 *  on the pool's free list only if the window has seen at least
 *  `CACHE_MIN_ALLOCATIONS_PER_PEAK` times the pool's peak concurrency of the
 *  last minute (`Entry::allocations_this_window` vs `peak_allocations()`).
 *  Otherwise the block goes straight back to the allocator, so a burst of
 *  rarely seen resolutions - screen resizing cycles through many one-shot
 *  sizes - leaves no cache behind: their blocks are returned as they are
 *  dropped. `make()` itself always serves from the pool, and a block the pool
 *  already holds is reused regardless, so a hot resolution keeps being served
 *  from the cache right after a prune resets the window.
 *
 *  The cache is also a `PeriodicRunner::Runnable`. About once a minute it prunes
 *  every pool down to twice the peak of the last minute, with at least half the
 *  pool's current size, so unused pools decay with a 60-second half-life and a
 *  resolution that stops being used eventually holds no blocks at all. A pass
 *  also deletes the entries that are fully idle - no live blocks and nothing
 *  allocated in the window - so a resolution that stops being used disappears
 *  from the map entirely. The same pass starts a fresh measurement window for
 *  the caching gate.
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
    //  What the cache keeps for one resolution: its pool, and the caching
    //  gate's input for the current measurement window.
    struct Entry{
        explicit Entry(size_t allocation_size)
            : pool(allocation_size, MAX_ALLOCATIONS)
        {}

        MemoryPool pool;
        //  The # of `make()` calls for this resolution since the last prune
        //  started a fresh window. Cleared together with the pool's peak.
        size_t allocations_this_window = 0;
    };


public:
    static VideoFrameBufferCache& instance();

    //  Returns an `ImageRGB32` of `resolution` whose pixels live in a buffer
    //  taken from that resolution's pool. The buffer goes back to the pool when
    //  the returned image is destroyed - unless the caching gate is closed for
    //  the resolution, in which case the block goes back to the allocator.
    ImageRGB32 make(Resolution resolution);

    //  `PeriodicRunner::Runnable`: prune the pools toward their recent usage.
    //  Runs on the periodic runner's thread. Returns without doing anything
    //  unless at least `PRUNE_PERIOD` has passed since the last prune.
    void run() noexcept override;

    //  Prune now, however recently the last prune ran. `run()` applies the
    //  period; tests use this to drive windows directly.
    void prune_now();

    //  The cache's entry for `resolution`, or null if it has none yet. For
    //  tests and diagnostics: reads the caching gate's inputs.
    const Entry* find_entry(Resolution resolution);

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
    //  A resolution only keeps a returned block when it has made at least this
    //  many allocations per unit of peak concurrency in the current window.
    static constexpr size_t CACHE_MIN_ALLOCATIONS_PER_PEAK = 4;

    //  The body of `run()`/`prune_now()`; the lock must be held.
    void prune_locked();

private:
    Mutex m_lock;
    std::map<Resolution, Entry> m_buffer_cache;
    //  When the last prune ran, for the "less than PRUNE_PERIOD has passed" guard.
    WallClock m_last_prune;
};



}
#endif
