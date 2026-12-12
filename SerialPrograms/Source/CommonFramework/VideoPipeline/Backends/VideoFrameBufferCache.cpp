/*  Video Frame Buffer Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <memory>
#include <vector>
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
    GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BUFFER_CACHE_HALF_LIFE.remove_listener(*this);

    //  Unregister every entry from the runner. `remove_runnable()` waits for
    //  an in-progress `run()` to finish, and that `run()` takes this cache's
    //  lock, so the lock must not be held here. The shutdown path stops the
    //  runner (Main.cpp) before any static is destructed, so no entry fires
    //  after that point; this is belt-and-suspenders.
    for (auto& pair : m_buffer_cache){
        global_periodic_runner().remove_runnable(pair.second);
    }
    for (auto& pair : m_free_list){
        global_periodic_runner().remove_runnable(pair.second);
    }
}
VideoFrameBufferCache::VideoFrameBufferCache(){
    //  Touch the settings before anything else: that makes the settings
    //  singleton's construction complete no later than this cache's, so it is
    //  destructed no sooner, and the destructor's listener removal runs
    //  against a live option.
    GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BUFFER_CACHE_HALF_LIFE.add_listener(*this);

    //  Touch the runner before the first entry is added to it. That makes the
    //  runner's construction complete no later than this cache's, so it is
    //  destructed no sooner, and the destructor's `remove_runnable()` calls
    //  run against a live runner.
    global_periodic_runner();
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
    const WallClock now = current_time();

    //  Adding the entry to the map is the first allocation. If it throws (a
    //  too-small block size, or `bad_alloc`), `try_emplace` leaves the map
    //  untouched and the exception propagates - strong safety.
    auto ret = m_buffer_cache.try_emplace(resolution, resolution, allocation_size, *this);
    Entry& entry = ret.first->second;

    if (ret.second){
        //  A fresh entry: register it with the runner, one period out. If the
        //  registration's allocation throws, unwind the map node and pass the
        //  exception up; `add_runnable()` has already undone its own side.
        try{
            global_periodic_runner().add_runnable(entry, MIN_PERIOD);
        }catch (...){
            m_buffer_cache.erase(ret.first);
            throw;
        }
    }
    ++entry.allocations_this_window;

    //  The allocation is a qualifying event.
    qualify_locked(entry, now);

    MemoryPool& pool = entry.pool;
    void* buffer;
    try{
        buffer = pool.allocate();
    }catch (...){
        //  The block could not be had: put the entry back the way it was -
        //  unregister and erase if this call created it - and pass the
        //  exception up.
        if (ret.second){
            global_periodic_runner().remove_runnable(entry);
            m_buffer_cache.erase(ret.first);
        }
        throw;
    }

    //  Hand the block back when the image is destroyed. The entry lives in the
    //  map, and `std::map` keeps element addresses stable, so the pointer stays
    //  valid - and an entry with a live block is never retired (retirement
    //  needs nothing live), so the entry outlives the freer too.
    //  `MemoryPool::free()` is not synchronized, so lock here too.
    Entry* entry_ptr = &entry;
    auto freer = [this, entry_ptr, buffer]{
        std::lock_guard<Mutex> lg(m_lock);
        //  The free is a qualifying event.
        qualify_locked(*entry_ptr, current_time());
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

    try{
        return ImageRGB32(std::make_unique<ImageRGB32_CustomFree>(
            buffer,
            bytes_per_row,
            resolution.width,
            resolution.height,
            std::move(freer)
        ));
    }catch (...){
        //  The owner could not be built: hand the block back to the pool and
        //  pass the exception up. The entry keeps the allocation count and its
        //  schedule; a block it holds with nothing live is released by the
        //  next prune.
        pool.free(buffer);
        throw;
    }
}

const VideoFrameBufferCache::Entry* VideoFrameBufferCache::find_entry(Resolution resolution) const{
    std::lock_guard<Mutex> lg(m_lock);
    auto it = m_buffer_cache.find(resolution);
    return it == m_buffer_cache.end() ? nullptr : &it->second;
}

void VideoFrameBufferCache::on_config_value_changed(void* object){
    std::lock_guard<Mutex> lg(m_lock);
    //  Re-schedule every live entry under the new cap, so a corrected setting
    //  takes effect at once instead of waiting for the next qualifying event.
    //  Retired entries keep their long dormancy: they wait for the free list
    //  to be cleared out.
    for (auto& pair : m_buffer_cache){
        if (!pair.second.dead){
            reschedule_locked(pair.second);
        }
    }
}

void VideoFrameBufferCache::prune_now(){
    std::lock_guard<Mutex> lg(m_lock);
    collect_free_list_locked();

    //  Collect the entries first: pruning one may retire it, which moves its
    //  map node to the free list and invalidates an iterator over
    //  `m_buffer_cache`. The node (and the entry's address) survives the move.
    std::vector<Entry*> entries;
    entries.reserve(m_buffer_cache.size());
    for (auto& pair : m_buffer_cache){
        if (!pair.second.dead){
            entries.push_back(&pair.second);
        }
    }
    for (Entry* entry : entries){
        prune_entry_locked(*entry);
    }
}

void VideoFrameBufferCache::Entry::run() noexcept{
    try{
        VideoFrameBufferCache& cache = owner;
        std::lock_guard<Mutex> lg(cache.m_lock);
        cache.prune_entry_locked(*this);
    }catch (...){
        //  A prune failure must not take the runner thread down; the entry
        //  keeps its schedule and tries again next time.
    }
}

//  The lock must be held.
void VideoFrameBufferCache::qualify_locked(Entry& entry, WallClock now){
    entry.last_event = now;
    reschedule_locked(entry);
}

//  The lock must be held.
void VideoFrameBufferCache::reschedule_locked(Entry& entry){
    //  The prune schedule is the span of this resolution's qualifying events,
    //  floored so a burst of events cannot spin the runner and capped at the
    //  global half-life, read straight from the option (`get()` is a
    //  read-locked value; `set()` reports changes outside its lock, so there
    //  is no lock-order tangle with this cache's lock). `edit_duration()`
    //  moves the schedule node without allocating, so re-timing per event is
    //  exception-free.
    const WallDuration half_life = std::max(
        std::chrono::duration_cast<WallDuration>(
            static_cast<MillisecondsOption&>(
                GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BUFFER_CACHE_HALF_LIFE
            ).get()
        ),
        MIN_PERIOD
    );
    const WallDuration span = entry.last_event - entry.first_event;
    const WallDuration period = std::max(MIN_PERIOD, std::min(span, half_life));
    global_periodic_runner().edit_duration(entry, period);
}

//  The lock must be held.
void VideoFrameBufferCache::prune_entry_locked(Entry& entry){
    if (entry.dead){
        //  A stray fire on an entry already retired: it is re-timed far out
        //  and waits for the free list to be cleared out.
        return;
    }

    //  Clear out the entries retired before this one: unregister them from
    //  the runner (safe - the runner is single-threaded, so nothing runs
    //  while this prune does) and destroy them.
    collect_free_list_locked();

    MemoryPool& pool = entry.pool;
    const size_t bytes_before = pool.bytes_allocated();

    if (pool.current_allocations() == 0 &&
        pool.peak_allocations() == 0 &&
        pool.total_allocations() == 0
    ){
        //  Nothing live, no peak and nothing allocated: the entry is idle, so
        //  retire it. The blocks it may still hold are released by the pool's
        //  destruction when the free list is cleared out. Safe against the
        //  freer: a block handed out keeps `current_allocations()` above zero
        //  until it is returned, and the freer takes this same lock.
        retire_locked(entry);
        return;
    }

    //  Keep twice the peak of this window, but at least half the pool's
    //  current size, so unused blocks decay with the entry's schedule.
    const size_t target = std::max(pool.peak_allocations() * 2, pool.total_allocations() / 2);

//    cout << "pool.peak_allocations() = " << pool.peak_allocations() << endl;
//    cout << "pool.total_allocations() = " << pool.total_allocations() << endl;

    pool.prune_unused(target);
    //  Start a fresh window for the next interval: the caching gate's
    //  allocation count starts over with the pool's peak.
    entry.allocations_this_window = 0;
    pool.clear_peak_allocations();

    const size_t bytes_after = pool.bytes_allocated();
    if (bytes_before != bytes_after){
        //  Logging can throw (the logger allocates); a failure to report a
        //  prune must not undo or interrupt it.
        try{
            global_logger_tagged().log(
                "Pruning video frame buffers for " + entry.resolution.to_string() + "... " +
                tostr_bytes(bytes_before) + " -> " + tostr_bytes(bytes_after)
            );
        }catch (...){
        }
    }

    if (pool.current_allocations() == 0 && pool.total_allocations() == 0 &&
        bytes_before != bytes_after
    ){
        //  This pass released the pool's last block: retire the entry now
        //  instead of waiting for another scheduled pass to find it empty. A
        //  pass that freed nothing leaves the entry to the checks above: an
        //  entry emptied by the caching gate (blocks released on return)
        //  waits for its next scheduled pass rather than retiring here.
        retire_locked(entry);
        return;
    }

    //  Re-schedule for the next prune of this pool: the span of its
    //  qualifying events so far, floored and capped.
    reschedule_locked(entry);
}

//  The lock must be held.
void VideoFrameBufferCache::retire_locked(Entry& entry){
    entry.dead = true;
    auto it = m_buffer_cache.find(entry.resolution);
    if (it == m_buffer_cache.end()){
        //  Should be impossible: the entry is in the map.
        return;
    }
    //  Move the node to the free list instead of erasing it: a node move does
    //  not allocate, so retiring an entry is exception-free. The entry keeps
    //  its runner registration until the free list is cleared out.
    m_free_list.insert(m_buffer_cache.extract(it));
    //  A dead entry cannot unregister itself from the runner - `run()` cannot
    //  call `remove_runnable()` on itself (it would wait for itself to stop
    //  being busy) - so re-time it far out and let the next prune's free-list
    //  clearing unregister it.
    global_periodic_runner().edit_duration(entry, DORMANT_PERIOD);
}

//  The lock must be held.
void VideoFrameBufferCache::collect_free_list_locked(){
    if (m_free_list.empty()){
        return;
    }
    //  `remove_runnable()` waits for a busy entry, and a waiting prune holds
    //  this cache's lock the busy entry's `run()` needs - a deadlock - but no
    //  free-list entry can be busy: retiring re-times it an hour out, and any
    //  prune runs long before that (the runner is single-threaded, so while
    //  this prune runs no entry's `run()` is executing or can start, and the
    //  free list is cleared at the start of every pruning run). Each entry
    //  here is idle, so the calls return without waiting.
    std::vector<Entry*> entries;
    entries.reserve(m_free_list.size());
    for (auto& pair : m_free_list){
        entries.push_back(&pair.second);
    }
    for (Entry* entry : entries){
        global_periodic_runner().remove_runnable(*entry);
    }
    m_free_list.clear();
}



}
