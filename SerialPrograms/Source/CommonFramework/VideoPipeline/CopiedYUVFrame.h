/*  Copied YUV Frame
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A VideoFrame that owns a copy of the planes of a YUV frame. For sources whose
 *  buffers must be handed back right away, like SDL camera frames.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_CopiedYUVFrame_H
#define PokemonAutomation_VideoPipeline_CopiedYUVFrame_H

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <map>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "VideoFrame.h"

namespace PokemonAutomation{


//  Reuses the byte buffers of copied frames, so a stream of frames of one size
//  allocates no buffer per frame. One process-wide pool per buffer size, in the
//  style of `VideoFrameBufferCache`, but with none of its machinery: the copy
//  path is a steady allocator at a couple of sizes, so there is no usage window
//  to gate on and no prune schedule to run. Only the latest size keeps idle
//  buffers; a buffer of an older size goes straight back to the allocator when
//  its last owner lets go.
//
//  The cache is never destroyed, so a buffer never needs to keep its pool
//  alive: it may outlive its source, and a mapped frame may outlive its frame.
//  Entries never leave the map, though: one map node and pool per distinct
//  size ever allocated stays for the process lifetime. Its memory is bounded,
//  because idle blocks are pruned and returned buffers of an older size go
//  back to the allocator, so the accumulation is negligible.
class CopiedYUVFrameBufferCache{
public:
    //  The most idle buffers kept for the latest size, unless more than this
    //  are in use at once.
    static constexpr size_t MAX_IDLE_BUFFERS = 8;

    //  The buffer returns to the cache, from any thread, when its last owner
    //  lets go.
    static std::shared_ptr<uint8_t[]> allocate(size_t bytes);

    //  How many buffers the cache holds for "bytes", in use or not: the latest
    //  size's, or 0 for a size the cache no longer serves.
    static size_t buffers(size_t bytes);

private:
    CopiedYUVFrameBufferCache() = default;
    ~CopiedYUVFrameBufferCache() = default;

    //  Leaked on purpose: a process-wide pool must outlive every buffer it
    //  handed out, and buffers may be returned after the static destructors
    //  have run.
    static CopiedYUVFrameBufferCache& instance(){
        static CopiedYUVFrameBufferCache* cache = new CopiedYUVFrameBufferCache();
        return *cache;
    }

    struct Entry;

    mutable Mutex m_lock;
    std::map<size_t, std::shared_ptr<Entry>> m_entries;
    //  The latest size allocated. Only its buffers are kept idle.
    size_t m_current = 0;
};


class CopiedYUVFrame : public VideoFrame{
public:
    //  Copy the planes of "source". The copy's rows are packed with no padding.
    //  "source" must be valid for its layout and size: the planes `YUVFrameView` names.
    //  The copy's buffer comes from `CopiedYUVFrameBufferCache`.
    CopiedYUVFrame(WallClock timestamp, const YUVFrameView& source);

    virtual ImageRGB32 to_ImageRGB32(bool force_full_range) const override;
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const override;

private:
    //  The mapped frames share the bytes, so they outlive this frame.
    std::shared_ptr<const uint8_t[]> m_bytes;
    YUVFrameView m_view;
};



}
#endif
