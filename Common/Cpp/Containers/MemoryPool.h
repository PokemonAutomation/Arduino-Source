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
 *  the limit as the live count drops back to it. `prune_unused()` frees every
 *  unused block at once.
 *
 *  Every block `allocate()` hands out must be given back to `free()` before the
 *  pool is destroyed. A block still live at destruction belongs to the caller,
 *  and freeing it afterwards is undefined.
 *
 *  `allocate()` and `free()` are safe from any number of threads.
 *
 */

#ifndef PokemonAutomation_Containers_MemoryPool_H
#define PokemonAutomation_Containers_MemoryPool_H

#include <stddef.h>
#include "Common/Cpp/Concurrency/Mutex.h"

namespace PokemonAutomation{



class MemoryPool{
public:
    ~MemoryPool();
    MemoryPool(MemoryPool&& x);
    void operator=(MemoryPool&& x);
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

    //  The # of blocks live, handed out by `allocate()` and not yet `free()`d.
    size_t current_allocations() const;
    //  The most `current_allocations()` has been.
    size_t peak_allocations() const;

    //  Deallocate all unused blocks.
    //  Returns the # of blocks freed.
    //  Const because it only changes the pool's cache, not what it has handed out.
    size_t prune_unused() const;

    //  Returns a new block of memory of size "allocation_size" with PA_ALIGNMENT.
    //  Throws `std::bad_alloc` if the memory allocation failed.
    void* allocate();

    //  Release the block of memory. The memory must be from this pool, and must
    //  not be used afterwards.
    void free(void* ptr);


private:
    //  Free every unused block. Call under the lock.
    void release_unused() const;

    size_t m_allocation_size;
    size_t m_max_allocations;
    //  Blocks handed out, and the most there have been.
    size_t m_current_allocations;
    size_t m_peak_allocations;
    //  Blocks on the free list, and the front of it. Mutable because
    //  `prune_unused()` is const: it only changes the pool's cache.
    mutable size_t m_unused_allocations;
    mutable void* m_free;
    mutable Mutex m_lock;
};



}
#endif