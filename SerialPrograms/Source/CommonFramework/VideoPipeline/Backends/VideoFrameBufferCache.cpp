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
    //  `ImageRGB32_CustomFree` packs the pixels, so a block holds `width * height`
    //  pixels of `sizeof(uint32_t)` each.
    const size_t allocation_size = resolution.width * resolution.height * sizeof(uint32_t);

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
        buffer, resolution.width, resolution.height, std::move(freer)
    ));
}



}