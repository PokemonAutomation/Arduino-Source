/*  Video Frame Buffer Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <memory>
#include "Common/Cpp/Time.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/GlobalServices.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "CommonFramework/ImageTypes/ImageRGB32_CustomFree.h"
#include "VideoFrameBufferCache.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{



VideoFrameBufferCache::~VideoFrameBufferCache(){
    //  The settings singleton outlives this cache (the constructor touches it
    //  before finishing, and statics destruct in reverse construction order),
    //  so unregistering the listener here is safe. Nothing changes an option
    //  during static destruction anyway.
    m_period_option->remove_listener(*this);
    //  Waits for any in-progress `run()` to finish, then it is not called again.
    global_periodic_runner().remove_runnable(*this);
}
VideoFrameBufferCache::VideoFrameBufferCache()
    : m_last_prune(current_time())
    , m_period(MIN_PERIOD)
{
    //  Touch the settings before anything else: that makes the settings
    //  singleton's construction complete no later than this cache's, so it is
    //  destructed no sooner, and the destructor's listener removal runs
    //  against a live option.
    ConfigOption& period_option =
        GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BUFFER_CACHE_HALF_LIFE;
    m_period_option = &period_option;
    m_period = std::max(
        std::chrono::duration_cast<WallDuration>(
            static_cast<MillisecondsOption&>(period_option).get()
        ),
        MIN_PERIOD
    );
    period_option.add_listener(*this);

    //  Touch the runner before adding this cache to it. That makes the runner's
    //  construction complete no later than this cache's, so it is destructed no
    //  sooner, and the destructor's `remove_runnable()` runs against a live
    //  runner. The shutdown path stops the runner (Main.cpp) before any static
    //  is destructed, so `run()` will not fire after that point.
    global_periodic_runner().add_runnable(*this, m_period);
}

VideoFrameBufferCache& VideoFrameBufferCache::instance(){
    static VideoFrameBufferCache cache;
    return cache;
}

ImageRGB32 VideoFrameBufferCache::make(Resolution resolution){
    //  Each row is rounded up to PA_ALIGNMENT, the layout ImageRGB32(w, h) uses, so
    //  every row starts aligned. ImageViewPlanar32's (width, height) ctor does the
    //  rounding; the stride is handed to the owner explicitly rather than
    //  re-derived there.
    const size_t bytes_per_row = ImageViewPlanar32(resolution.width, resolution.height).bytes_per_row();
    const size_t allocation_size = bytes_per_row * resolution.height;

//    cout << "VideoFrameBufferCache::make(): " << tostr_bytes(allocation_size) << endl;

    std::lock_guard<Mutex> lg(m_lock);
    Entry& entry = m_buffer_cache
        .try_emplace(resolution, allocation_size)
        .first->second;
    ++entry.allocations_this_window;
    MemoryPool& pool = entry.pool;

    void* buffer = pool.allocate();

    //  Hand the block back when the image is destroyed. The entry lives in the
    //  map, and `std::map` keeps element addresses stable, so the pointer stays
    //  valid - and an entry with a live block is never pruned away (the prune
    //  only deletes entries with no live blocks), so the entry outlives the
    //  freer too. `MemoryPool::free()` is not synchronized, so lock here too.
    Entry* entry_ptr = &entry;
    auto freer = [this, entry_ptr, buffer]{
        std::lock_guard<Mutex> lg(m_lock);
        MemoryPool& pool = entry_ptr->pool;
        if (entry_ptr->allocations_this_window < CACHE_MIN_ALLOCATIONS_PER_PEAK * pool.peak_allocations()){
            //  The caching gate is closed: this resolution is not allocating
            //  often enough relative to its peak concurrency for the pool to
            //  pay for itself, so the block goes back to the allocator instead
            //  of being cached. (A block returned right after a window reset,
            //  with the peak back at zero, is kept: the gate only ever stops
            //  the pool from growing.)
            pool.free_and_release(buffer);
        }else{
            pool.free(buffer);
        }
    };

    return ImageRGB32(std::make_unique<ImageRGB32_CustomFree>(
        buffer, bytes_per_row, resolution.width, resolution.height, std::move(freer)
    ));
}

const VideoFrameBufferCache::Entry* VideoFrameBufferCache::find_entry(Resolution resolution){
    std::lock_guard<Mutex> lg(m_lock);
    auto it = m_buffer_cache.find(resolution);
    return it == m_buffer_cache.end() ? nullptr : &it->second;
}

void VideoFrameBufferCache::on_config_value_changed(void* object){
    WallDuration period;
    {
        std::lock_guard<Mutex> lg(m_lock);
        period = std::max(
            std::chrono::duration_cast<WallDuration>(
                static_cast<MillisecondsOption&>(*m_period_option).get()
            ),
            MIN_PERIOD
        );
        m_period = period;
    }
    //  Re-time the runner's next fire and the prune guard. `edit_duration()`
    //  takes the runner's own lock; holding this cache's lock across it would
    //  only risk lock-order tangles with `run()`, which it does not need.
    global_periodic_runner().edit_duration(*this, period);
}

void VideoFrameBufferCache::run() noexcept{
    std::lock_guard<Mutex> lg(m_lock);
    const WallClock now = current_time();
    //  The runner schedules each slot at the previous slot's scheduled time
    //  plus the period - an exact grid - and never runs a slot before its
    //  time, only a hair after it (wake-up overshoot). This guard measures
    //  from when the last prune actually ran, which is also a hair after its
    //  slot, so a strict comparison would skip the slot that lands on
    //  schedule whenever the overshoots don't line up and stretch the
    //  average interval toward twice the period. Allow the guard to run up
    //  to a quarter of the period early: on-schedule slots then always run
    //  (pruning on average exactly once per period), while still skipping
    //  the bursts a stalled runner fires back-to-back while it catches up
    //  on slots missed during a suspend. The runner also fires once
    //  immediately on registration, which this skips.
    if (now - m_last_prune + m_period / 4 < m_period){
        return;
    }
    prune_locked();
}

void VideoFrameBufferCache::prune_now(){
    std::lock_guard<Mutex> lg(m_lock);
    prune_locked();
}

WallDuration VideoFrameBufferCache::period(){
    std::lock_guard<Mutex> lg(m_lock);
    return m_period;
}

//  The lock must be held.
void VideoFrameBufferCache::prune_locked(){
    const WallClock now = current_time();

    size_t bytes_before = 0;
    size_t bytes_after = 0;

    m_last_prune = now;
    for (auto it = m_buffer_cache.begin(); it != m_buffer_cache.end(); ){

        MemoryPool& pool = it->second.pool;
        bytes_before += pool.bytes_allocated();

        if (pool.current_allocations() == 0 &&
            pool.peak_allocations() == 0 &&
            pool.total_allocations() == 0
        ){
            //  Nothing live and nothing allocated in this window: the entry
            //  is idle, so drop it entirely. The pool's destructor frees the
            //  unused blocks it may still hold. Safe against the freer: a
            //  block handed out keeps `current_allocations()` above zero until
            //  it is returned, and the freer takes this same lock.
            it = m_buffer_cache.erase(it);
            continue;
        }

        //  Keep twice the peak of this window, but at least half the pool's
        //  current size, so unused blocks decay with a m_period half-life.
        const size_t target = std::max(pool.peak_allocations() * 2, pool.total_allocations() / 2);

//        cout << "pool.peak_allocations() = " << pool.peak_allocations() << endl;
//        cout << "pool.total_allocations() = " << pool.total_allocations() << endl;

        pool.prune_unused(target);
        //  Start a fresh window for the next interval: the caching gate's
        //  allocation count starts over with the pool's peak.
        it->second.allocations_this_window = 0;
        pool.clear_peak_allocations();

        bytes_after += pool.bytes_allocated();
        ++it;
    }

    if (bytes_before != bytes_after){
        global_logger_tagged().log(
            "Pruning video frame buffer... " +
            tostr_bytes(bytes_before) + " -> " + tostr_bytes(bytes_after)
        );
    }
}



}
