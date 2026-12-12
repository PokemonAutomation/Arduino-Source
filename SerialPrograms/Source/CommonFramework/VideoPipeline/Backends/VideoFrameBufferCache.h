/*  Video Frame Buffer Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A singleton that hands out `ImageRGB32`s backed by a `MemoryPool`, one pool
 *  per resolution. `make()` looks the resolution up in `m_buffer_cache` and
 *  takes a buffer from its pool; the returned `ImageRGB32` gives the buffer
 *  back to the pool when it is destroyed, so steady-state frames reuse the
 *  same blocks instead of allocating a new one each frame.
 *
 *  A resolution whose usage does not pay for its pool only keeps blocks while
 *  it is allocating often enough: when a block is returned, the freer keeps it
 *  on the pool's free list only if the window has seen at least
 *  `CACHE_MIN_ALLOCATIONS_PER_PEAK` times the pool's peak concurrency
 *  (`Entry::allocations_this_window` vs `peak_allocations()`). Otherwise the
 *  block goes straight back to the allocator. `make()` itself always serves
 *  from the pool, and a block the pool already holds is reused regardless.
 *
 *  Each entry is its own `PeriodicRunner::Runnable`, pruned at exactly its
 *  own schedule and independent of the other pools. Both allocations and frees
 *  are qualifying events: every event records the time and re-schedules the
 *  entry's next prune for `clamp(last event - first event, MIN_PERIOD,
 *  half-life)` from now - the time span this resolution's usage covers, so a
 *  resolution seen only briefly during a resize sweep is pruned (and retired)
 *  on a ~second scale while an established one decays at the global half-life
 *  (the "Video Buffer Cache Half-Life" option). A prune keeps twice the peak
 *  of the window, at least half the pool's size, and resets the window; an
 *  entry that is nothing live, no peak and no blocks is retired by moving its
 *  map node to `m_free_list` (a node move, so exception-free) and re-timing it
 *  far out - a dead entry cannot unregister itself from the runner from
 *  inside its own `run()`. The free list is cleared out at the start of any
 *  pruning run, from any pool: those entries are unregistered and destroyed
 *  there. The cache listens to the half-life option; a change applies from
 *  each entry's next re-schedule.
 *
 *  `MemoryPool` is not synchronized, so the mutex guards `make()`, the freer
 *  that returns a buffer, and the entry prunes.
 *
 *  The operations are strongly exception safe: `make()` unwinds its map node
 *  (and the runner registration) and passes the exception up if the
 *  registration or the block allocation throws; the free path only does
 *  operations that cannot throw; retirement moves map nodes, which does not
 *  allocate; and a logging failure on the prune path is swallowed rather than
 *  undoing or interrupting the prune.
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
#include "Common/Cpp/Options/ConfigOption.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"

namespace PokemonAutomation{



class VideoFrameBufferCache : public ConfigOption::Listener{
public:
    //  What the cache keeps for one resolution: its pool, the caching gate's
    //  input for the current measurement window, the entry's qualifying-event
    //  times, and its own prune schedule.
    struct Entry : public PeriodicRunner::Runnable{
        Entry(Resolution resolution, size_t allocation_size, VideoFrameBufferCache& owner)
            : pool(allocation_size, MAX_ALLOCATIONS)
            , owner(owner)
            , resolution(resolution)
            , first_event(current_time())
            , last_event(first_event)
        {}

        MemoryPool pool;
        VideoFrameBufferCache& owner;
        Resolution resolution;

        //  The first and most recent qualifying events (allocations and
        //  frees) for this resolution. Their span drives the prune schedule.
        WallClock first_event;
        WallClock last_event;

        //  The # of `make()` calls for this resolution since the last prune
        //  started a fresh window. Cleared together with the pool's peak.
        size_t allocations_this_window = 0;

        //  True once the entry has been retired to the cache's free list:
        //  its runner registration is on its way out, and stray fires do
        //  nothing.
        bool dead = false;

        //  `PeriodicRunner::Runnable`: prune this pool at its scheduled time
        //  and re-schedule the next one. Runs on the periodic runner's thread.
        void run() noexcept override;
    };


public:
    static VideoFrameBufferCache& instance();

    //  Returns an `ImageRGB32` of `resolution` whose pixels live in a buffer
    //  taken from that resolution's pool. The buffer goes back to the pool when
    //  the returned image is destroyed - unless the caching gate is closed for
    //  the resolution, in which case the block goes back to the allocator.
    ImageRGB32 make(Resolution resolution);

    //  `ConfigOption::Listener`: the half-life option changed; it applies from
    //  each entry's next re-schedule.
    void on_config_value_changed(void* object) override;

    //  Prune every entry now, however recently they were pruned. Tests use
    //  this to drive the windows directly.
    void prune_now();

    //  The half-life cap, from the "Video Buffer Cache Half-Life" option
    //  (floored at `MIN_PERIOD`). For tests and diagnostics.
    WallDuration half_life() const;

    //  The cache's live entry for `resolution`, or null if it has none. For
    //  tests and diagnostics: reads the caching gate's inputs.
    const Entry* find_entry(Resolution resolution) const;


private:
    ~VideoFrameBufferCache();
    VideoFrameBufferCache(const VideoFrameBufferCache&) = delete;
    void operator=(const VideoFrameBufferCache&) = delete;

    VideoFrameBufferCache();

    //  The most blocks a single pool holds while they are not live. Grows past
    //  this only while more blocks are live, and trims back down to it.
    static constexpr size_t MAX_ALLOCATIONS = 16;

    //  A resolution only keeps a returned block when it has made at least this
    //  many allocations per unit of peak concurrency in the current window.
    static constexpr size_t CACHE_MIN_ALLOCATIONS_PER_PEAK = 4;

    //  The floor for the prune schedule: a prune more often than this would
    //  only burn CPU.
    static constexpr WallDuration MIN_PERIOD = std::chrono::seconds(1);

    //  A retired entry is re-timed this far out until the free list is cleared
    //  out: far enough that it will not fire in practice, and a stray fire
    //  does nothing.
    static constexpr WallDuration DORMANT_PERIOD = std::chrono::hours(1);

    //  Records a qualifying event (an allocation or a free) and re-schedules
    //  the entry's next prune for the event span, floored and capped. The
    //  lock must be held.
    void qualify_locked(Entry& entry, WallClock now);

    //  Re-schedules the entry's next prune for the span of its qualifying
    //  events so far, floored and capped. The lock must be held.
    void reschedule_locked(Entry& entry);

    //  The body of an entry's `run()`: clears the free list, prunes this pool,
    //  and re-schedules or retires the entry. The lock must be held.
    void prune_entry_locked(Entry& entry);

    //  Moves a dead entry's map node to the free list (a node move, so no
    //  allocation) and re-times it far out. The live map's lock must be held.
    void retire_locked(Entry& entry);

    //  Unregisters the free list's entries from the runner and destroys them.
    //  Safe from any prune: the runner is single-threaded, so no entry is
    //  running while this one is. The lock must be held.
    void collect_free_list_locked();


private:
    mutable Mutex m_lock;
    std::map<Resolution, Entry> m_buffer_cache;

    //  Retired entries waiting to be cleared out: emptied by their own prune,
    //  reclaimed at the start of the next one.
    std::map<Resolution, Entry> m_free_list;

    //  The half-life cap, from the "Video Buffer Cache Half-Life" option.
    WallDuration m_half_life;

    //  The option this cache listens to, as its base: the concrete
    //  `MillisecondsOption` is read via `static_cast` in the .cpp (keeping the
    //  options headers out of this one). Never null after construction. The
    //  constructor touches the settings singleton before finishing, so the
    //  settings outlive this cache and the destructor can unregister the
    //  listener safely.
    ConfigOption* m_half_life_option;
};



}
#endif
