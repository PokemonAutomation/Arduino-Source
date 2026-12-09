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
    std::lock_guard<Mutex> lg(m_lock);
    release_unused();
}

MemoryPool::MemoryPool(MemoryPool&& x)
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

void MemoryPool::operator=(MemoryPool&& x){
    if (this == &x){
        return;
    }
    std::lock_guard<Mutex> lg(m_lock);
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

size_t MemoryPool::current_allocations() const{
    std::lock_guard<Mutex> lg(m_lock);
    return m_current_allocations;
}

size_t MemoryPool::peak_allocations() const{
    std::lock_guard<Mutex> lg(m_lock);
    return m_peak_allocations;
}

size_t MemoryPool::prune_unused() const{
    std::lock_guard<Mutex> lg(m_lock);
    const size_t ret = m_unused_allocations;
    release_unused();
    return ret;
}

void* MemoryPool::allocate(){
    std::lock_guard<Mutex> lg(m_lock);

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

void MemoryPool::free(void* ptr){
    if (ptr == nullptr){
        return;
    }

    std::lock_guard<Mutex> lg(m_lock);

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


void MemoryPool::release_unused() const{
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