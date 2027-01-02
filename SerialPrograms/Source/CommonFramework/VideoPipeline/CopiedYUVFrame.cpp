/*  Copied YUV Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <cstdint>
#include <cstring>
#include <array>
#include <algorithm>
#include <map>
#include <utility>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Containers/MemoryPool.h"
#include "CopiedYUVFrame.h"

namespace PokemonAutomation{
namespace{


struct PlaneShape{
    size_t row_bytes = 0;
    size_t rows = 0;
};

//  The bytes per row and the rows of each plane of a frame, in memory order.
//  Return 0 planes for a pixel format with none.
size_t plane_shapes(std::array<PlaneShape, 3>& shapes, FramePixelFormat pixel_format, size_t width, size_t height){
    const size_t chroma_width = (width + 1) / 2;
    const size_t chroma_height = (height + 1) / 2;
    switch (pixel_format){
    case FramePixelFormat::YUYV:
    case FramePixelFormat::UYVY:
        shapes[0] = {width * 2, height};
        return 1;
    case FramePixelFormat::YUV420P:
    case FramePixelFormat::YV12:
        shapes[0] = {width, height};
        shapes[1] = {chroma_width, chroma_height};
        shapes[2] = {chroma_width, chroma_height};
        return 3;
    case FramePixelFormat::NV12:
    case FramePixelFormat::NV21:
        shapes[0] = {width, height};
        shapes[1] = {chroma_width * 2, chroma_height};
        return 2;
    }
    return 0;
}


class MappedCopiedYUVFrame : public MappedYUVFrame{
public:
    MappedCopiedYUVFrame(std::shared_ptr<const uint8_t[]> bytes, const YUVFrameView& view)
        : m_bytes(std::move(bytes))
    {
        m_view = view;
    }

private:
    std::shared_ptr<const uint8_t[]> m_bytes;
};


}


//  The buffers of one size.
struct CopiedYUVFrameBufferCache::Entry{
    Entry(size_t bytes)
        //  A pooled block is never smaller than a pointer.
        : pool(std::max(bytes, sizeof(void*)), MAX_IDLE_BUFFERS)
    {}

    MemoryPool pool;
};

std::shared_ptr<uint8_t[]> CopiedYUVFrameBufferCache::allocate(size_t bytes){
    CopiedYUVFrameBufferCache& cache = instance();
    std::lock_guard<Mutex> lg(cache.m_lock);
    auto it = cache.m_entries.find(bytes);
    if (it == cache.m_entries.end()){
        it = cache.m_entries.emplace(bytes, std::make_shared<Entry>(bytes)).first;
    }
    std::shared_ptr<Entry> entry = it->second;
    //  If this throws, nothing was taken and the cache's size is unchanged;
    //  at most an empty entry for this size stays in the map, which the next
    //  allocate() reuses.
    uint8_t* buffer = static_cast<uint8_t*>(entry->pool.allocate());
    if (cache.m_current != bytes){
        cache.m_current = bytes;
        //  Idle memory belongs to the latest size only: every other size keeps
        //  just its buffers in use, and its returned buffers go straight back
        //  to the allocator (see the deleter below).
        for (const auto& entry : cache.m_entries){
            if (entry.first != bytes){
                entry.second->pool.prune_unused(0);
            }
        }
    }
    return std::shared_ptr<uint8_t[]>(
        buffer,
        [entry, bytes, &cache](uint8_t* ptr){
            std::lock_guard<Mutex> lg(cache.m_lock);

            if (cache.m_current != bytes){
                //  This size is no longer the latest: give the memory straight
                //  back instead of keeping it idle for a size nothing asks for.
                entry->pool.free_and_release(ptr);
            } else{
                entry->pool.free(ptr);
            }
        }
    );
}

size_t CopiedYUVFrameBufferCache::buffers(size_t bytes){
    CopiedYUVFrameBufferCache& cache = instance();
    std::lock_guard<Mutex> lg(cache.m_lock);
    auto it = cache.m_entries.find(bytes);
    if (it == cache.m_entries.end() || cache.m_current != bytes){
        return 0;
    }
    return it->second->pool.total_allocations();
}



CopiedYUVFrame::CopiedYUVFrame(WallClock timestamp, const YUVFrameView& source)
    : VideoFrame(timestamp)
    , m_view(source)
{
    std::array<PlaneShape, 3> shapes;
    const size_t planes = plane_shapes(shapes, source.pixel_format, source.width, source.height);

    size_t total = 0;
    for (size_t c = 0; c < planes; c++){
        total += shapes[c].row_bytes * shapes[c].rows;
    }

    //  Uninitialized: every byte is written below.
    std::shared_ptr<uint8_t[]> bytes = CopiedYUVFrameBufferCache::allocate(total);
    uint8_t* dst = bytes.get();
    for (size_t c = 0; c < planes; c++){
        const uint8_t* src = source.planes[c].data;
        const size_t src_stride = source.planes[c].bytes_per_row;
        m_view.planes[c] = {dst, shapes[c].row_bytes};
        for (size_t row = 0; row < shapes[c].rows; row++){
            memcpy(dst, src, shapes[c].row_bytes);
            dst += shapes[c].row_bytes;
            src += src_stride;
        }
    }
    for (size_t c = planes; c < 3; c++){
        m_view.planes[c] = YUVFramePlane();
    }
    m_bytes = std::move(bytes);
}

ImageRGB32 CopiedYUVFrame::to_ImageRGB32(bool force_full_range) const{
    return convert_YUV_frame_to_ImageRGB32(m_view, force_full_range);
}
std::unique_ptr<MappedYUVFrame> CopiedYUVFrame::map_YUV() const{
    if (!can_convert_YUV_frame(m_view.pixel_format, m_view.width, m_view.height)){
        return nullptr;
    }
    return std::make_unique<MappedCopiedYUVFrame>(m_bytes, m_view);
}



}
