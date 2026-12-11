/*  Memory Pool
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <new>
#include "Common/Cpp/Exceptions.h"
#include "Common/Compiler.h"
#include "AlignedMalloc.h"
#include "MemoryPool.h"

namespace PokemonAutomation{



MemoryPool::~MemoryPool(){
    //  Blocks still handed out belong to the caller. See the class comment.
    release_unused();
}

MemoryPool::MemoryPool(MemoryPool&& x) noexcept
    : m_allocation_size(x.m_allocation_size)
    , m_max_allocations(x.m_max_allocations)
    , m_current_allocations(x.m_current_allocations)
    , m_peak_allocations(x.m_peak_allocations)
    , m_unused_allocations(x.m_unused_allocations)
    , m_free(x.m_free)
{
    x.m_allocation_size = 0;
    x.m_max_allocations = 0;
    x.m_current_allocations = 0;
    x.m_peak_allocations = 0;
    x.m_unused_allocations = 0;
    x.m_free = nullptr;
}

void MemoryPool::operator=(MemoryPool&& x) noexcept{
    if (this == &x){
        return;
    }
    //  Free our own unused blocks before taking over. Blocks this pool has
    //  handed out belong to the caller, like in the destructor.
    release_unused();

    m_allocation_size = x.m_allocation_size;
    m_max_allocations = x.m_max_allocations;
    m_current_allocations = x.m_current_allocations;
    m_peak_allocations = x.m_peak_allocations;
    m_unused_allocations = x.m_unused_allocations;
    m_free = x.m_free;

    x.m_allocation_size = 0;
    x.m_max_allocations = 0;
    x.m_current_allocations = 0;
    x.m_peak_allocations = 0;
    x.m_unused_allocations = 0;
    x.m_free = nullptr;
}


MemoryPool::MemoryPool(size_t allocation_size, size_t max_allocations)
    : m_allocation_size(allocation_size)
    , m_max_allocations(max_allocations)
    , m_current_allocations(0)
    , m_peak_allocations(0)
    , m_unused_allocations(0)
    , m_free(nullptr)
{
    if (allocation_size < sizeof(void*)){
        throw InternalProgramError(
            nullptr, PA_CURRENT_FUNCTION,
            "A pooled block must be at least sizeof(void*) bytes, to hold a pointer to the next free block."
        );
    }
}

size_t MemoryPool::bytes_allocated() const{
    return m_allocation_size * total_allocations();
}
size_t MemoryPool::current_allocations() const{
    return m_current_allocations;
}
size_t MemoryPool::total_allocations() const{
    return m_current_allocations + m_unused_allocations;
}
size_t MemoryPool::peak_allocations() const{
    return m_peak_allocations;
}
void MemoryPool::clear_peak_allocations(){
    m_peak_allocations = 0;
}

size_t MemoryPool::prune_unused(size_t target_size){
    //  Free unused blocks until the pool holds at most `target_size` blocks in
    //  total, but never below the # of live blocks, which belong to the caller.
    //  A target at or below the live count frees every unused block; one at or
    //  above the current total is a no-op.
    const size_t total = m_current_allocations + m_unused_allocations;
    if (total <= target_size){
        return 0;
    }
    size_t ret = total - target_size;
    if (ret > m_unused_allocations){
        ret = m_unused_allocations;
    }
    for (size_t i = 0; i < ret; i++){
        void* next = *(void**)m_free;
        aligned_free(m_free);
        m_free = next;
        m_unused_allocations--;
    }
    return ret;
}

void* MemoryPool::allocate(){
    void* ret = m_free;
    if (ret != nullptr){
        //  Pop the front of the free list. The first bytes of a free block are
        //  the pointer to the next free block.
        m_free = *(void**)ret;
        m_unused_allocations--;
    }else{
        //  No free block. `aligned_malloc()` throws `std::bad_alloc` on failure.
        ret = aligned_malloc(m_allocation_size, PA_ALIGNMENT);
    }

    m_current_allocations++;
    if (m_current_allocations > m_peak_allocations){
        m_peak_allocations = m_current_allocations;
    }
    return ret;
}

void MemoryPool::free_and_release(void* ptr) noexcept{
    if (ptr == nullptr){
        return;
    }

    //  Hand the block back to the allocator instead of parking it on the free
    //  list. The block was never on the free list, so the list is untouched.
    aligned_free(ptr);
    m_current_allocations--;
}


void MemoryPool::free(void* ptr) noexcept{
    if (ptr == nullptr){
        return;
    }

    //  Push the block onto the front of the free list.
    *(void**)ptr = m_free;
    m_free = ptr;
    m_unused_allocations++;
    m_current_allocations--;

    //  While no more than max_allocations blocks are live, keep the pool at
    //  most max_allocations blocks: free the unused blocks over the limit.
    //  Above the limit, the pool grows exactly to match the live count and
    //  keeps every block, so a burst does not allocate again as it unwinds.
    if (m_current_allocations <= m_max_allocations){
        while (m_unused_allocations > m_max_allocations - m_current_allocations){
            void* next = *(void**)m_free;
            aligned_free(m_free);
            m_free = next;
            m_unused_allocations--;
        }
    }
}


void MemoryPool::release_unused(){
    void* ptr = m_free;
    while (ptr != nullptr){
        void* next = *(void**)ptr;
        aligned_free(ptr);
        ptr = next;
    }
    m_free = nullptr;
    m_unused_allocations = 0;
}



}
