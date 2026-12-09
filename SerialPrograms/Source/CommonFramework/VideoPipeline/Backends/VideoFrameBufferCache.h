/*  Video Frame Buffer Cache
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A singleton that hands out `ImageRGB32`s backed by buffers from a
 *  `MemoryPool`, one pool per resolution. `make()` looks the resolution up in
 *  `m_buffer_cache` and takes a buffer from its pool; the returned `ImageRGB32`
 *  gives the buffer back to the pool when it is destroyed, so steady-state
 *  frames reuse the same blocks instead of allocating a new one each frame.
 *
 *  `MemoryPool` is not synchronized, so the mutex guards both `make()` and the
 *  freer that returns a buffer.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoFrameBufferCache_H
#define PokemonAutomation_VideoPipeline_VideoFrameBufferCache_H

#include <map>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Containers/MemoryPool.h"
#include "Common/Cpp/ImageResolution.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"

namespace PokemonAutomation{



class VideoFrameBufferCache{
public:
    static VideoFrameBufferCache& instance();

    //  Returns an `ImageRGB32` of `resolution` whose pixels live in a buffer
    //  taken from that resolution's pool. The buffer goes back to the pool when
    //  the returned image is destroyed.
    ImageRGB32 make(Resolution resolution);

private:
    VideoFrameBufferCache();

    //  The most blocks a single pool holds while they are not live. Grows past
    //  this only while more blocks are live, and trims back down to it.
    static constexpr size_t MAX_ALLOCATIONS = 16;

private:
    Mutex m_lock;
    std::map<Resolution, MemoryPool> m_buffer_cache;
};



}
#endif