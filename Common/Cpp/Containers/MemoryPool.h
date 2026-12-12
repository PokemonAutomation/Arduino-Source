/*  Memory Pool
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A pool of fixed-size memory blocks, for buffers that are allocated and freed
 *  often at the same size, like the RGB32 images of video frames.
 *
 *  Blocks come from `aligned_malloc()` at `PA_ALIGNMENT`. A freed block goes on
 *  a free list that runs through the blocks themselves: the first bytes of a
 *  freed block hold a pointer to the next free block, so a block is at least
 *  `sizeof(void*)` bytes. `allocate()` pops the front of the free list, and
 *  only allocates a new block when the free list is empty.
 *
 *  The pool holds at most `max_allocations` blocks while that many blocks are
 *  not live. When more blocks are live than `max_allocations`, the pool grows
 *  past the limit, exactly to match the live count, and frees the blocks over
 *  the limit as the live count drops back to it. `prune_unused()` frees unused
 *  blocks down to a target total. `free_and_release()` hands a single returned
 *  block straight back to the allocator instead of caching it on the free list,
 *  for callers that decide a block is not worth keeping.
 *
 *  Every block `allocate()` hands out must be given back to `free()` before the
 *  pool is destroyed. A block still live at destruction belongs to the caller,
 *  and freeing it afterwards is undefined.
 *
 *  `allocate()` and `free()` are not synchronized: if threads share a pool,
 *  the caller must synchronize them.
 *
 */

#ifndef PokemonAutomation_Containers_MemoryPool_H
#define PokemonAutomation_Containers_MemoryPool_H

#include <stddef.h>

namespace PokemonAutomation{



class MemoryPool{
public:
    ~MemoryPool();
    MemoryPool(MemoryPool&& x) noexcept;
    void operator=(MemoryPool&& x) noexcept;
    MemoryPool(const MemoryPool& x) = delete;
    void operator=(const MemoryPool& x) = delete;


public:
    //  allocation_size: Size of the allocation block. At least `sizeof(void*)`,
    //  so a free block can hold a pointer to the next free block.
    //  max_allocations: Do not exceed this.
    //  If the # of live allocations exceeds this, then the pool will grow exactly
    //  to match the live count and free as it decreases back to this limit.
    //  Throws `InternalProgramError` if allocation_size is too small.
    MemoryPool(size_t allocation_size, size_t max_allocations);

    size_t bytes_allocated() const;

    //  The # of blocks live, handed out by `allocate()` and not yet `free()`d.
    size_t current_allocations() const;
    //  The total # of blocks the pool holds: live + unused.
    size_t total_allocations() const;
    //  The most `current_allocations()` has been.
    size_t peak_allocations() const;
    //  Reset `peak_allocations()` to zero, to start a fresh measurement window.
    void clear_peak_allocations();

    //  Deallocate unused blocks, bringing the total # of blocks the pool holds
    //  (live + unused) down to `target_size`, but never below the # of live
    //  blocks. A `target_size` at or below the live count frees every unused
    //  block; one above the current total is a no-op.
    //  Returns the # of blocks freed.
    size_t prune_unused(size_t target_size = 0);

    //  Returns a new block of memory of size "allocation_size" with PA_ALIGNMENT.
    //  Throws `std::bad_alloc` if the memory allocation failed.
    void* allocate();

    //  Release the block of memory. The memory must be from this pool, and must
    //  not be used afterwards.
    //  If the block's guard bytes detect heap corruption, reports the error and
    //  crashes to give the crash handler a chance to write a minidump; it does
    //  not throw.
    void free(void* ptr) noexcept;

    //  Like `free()`, but the block goes back to the allocator instead of the
    //  free list: the pool does not cache it for a later `allocate()`.
    //  Same corruption behavior as `free()`: reports and crashes rather than
    //  throwing.
    void free_and_release(void* ptr) noexcept;


private:
    //  Free every unused block.
    void release_unused();

    size_t m_allocation_size;
    size_t m_max_allocations;
    //  Blocks handed out, and the most there have been.
    size_t m_current_allocations;
    size_t m_peak_allocations;
    //  Blocks on the free list, and the front of it.
    size_t m_unused_allocations;
    void* m_free;
};



}
#endif
