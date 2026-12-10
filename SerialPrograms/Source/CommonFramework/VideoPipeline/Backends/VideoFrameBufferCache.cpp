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
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/ImageTypes/ImageRGB32_CustomFree.h"
#include "VideoFrameBufferCache.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{



VideoFrameBufferCache::~VideoFrameBufferCache(){
    //  Waits for any in-progress `run()` to finish, then it is not called again.
    global_periodic_runner().remove_runnable(*this);
}
VideoFrameBufferCache::VideoFrameBufferCache()
    : m_last_prune(current_time())
{
    //  Touch the runner before adding this cache to it. That makes the runner's
    //  construction complete no later than this cache's, so it is destructed no
    //  sooner, and the destructor's `remove_runnable()` runs against a live
    //  runner. The shutdown path stops the runner (Main.cpp) before any static
    //  is destructed, so `run()` will not fire after that point.
    global_periodic_runner().add_runnable(*this, PRUNE_PERIOD);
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
    MemoryPool& pool = m_buffer_cache
        .try_emplace(resolution, allocation_size, MAX_ALLOCATIONS)
        .first->second;

    void* buffer = pool.allocate();

    //  Hand the block back when the image is destroyed. The pool lives in the
    //  map, and `std::map` keeps element addresses stable, so the pointer stays
    //  valid. `MemoryPool::free()` is not synchronized, so lock here too.
    MemoryPool* pool_ptr = &pool;
    auto freer = [this, pool_ptr, buffer]{
        std::lock_guard<Mutex> lg(m_lock);
        pool_ptr->free(buffer);
    };

    return ImageRGB32(std::make_unique<ImageRGB32_CustomFree>(
        buffer, bytes_per_row, resolution.width, resolution.height, std::move(freer)
    ));
}

void VideoFrameBufferCache::run() noexcept{
    std::lock_guard<Mutex> lg(m_lock);
    const WallClock now = current_time();
    if (now - m_last_prune < PRUNE_PERIOD){
        //  Less than a minute since the last prune. The runner also fires once
        //  immediately on registration, which this skips.
        return;
    }

    size_t bytes_before = 0;
    size_t bytes_after = 0;

    m_last_prune = now;
    for (auto& entry : m_buffer_cache){
        MemoryPool& pool = entry.second;
        bytes_before += pool.bytes_allocated();

        //  Keep twice the peak of this window, but at least half the pool's
        //  current size, so unused blocks decay with a 60-second half-life.
        const size_t target = std::max(pool.peak_allocations() * 2, pool.total_allocations() / 2);

//        cout << "pool.peak_allocations() = " << pool.peak_allocations() << endl;
//        cout << "pool.total_allocations() = " << pool.total_allocations() << endl;

        pool.prune_unused(target);
        //  Start a fresh window for the next interval.
        pool.clear_peak_allocations();

        bytes_after += pool.bytes_allocated();
    }

    if (bytes_before != bytes_after){
        global_logger_tagged().log(
            "Pruning video frame buffer... " +
            tostr_bytes(bytes_before) + " -> " + tostr_bytes(bytes_after)
        );
    }
}



}
