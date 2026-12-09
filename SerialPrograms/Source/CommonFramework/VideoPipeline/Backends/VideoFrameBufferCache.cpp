/*  Video Frame Buffer Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <memory>
#include "CommonFramework/ImageTypes/ImageRGB32_CustomFree.h"
#include "VideoFrameBufferCache.h"

namespace PokemonAutomation{



VideoFrameBufferCache::VideoFrameBufferCache(){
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



}