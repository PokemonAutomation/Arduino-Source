/*  Aligned Malloc
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Copy-edited from:
 *      https://github.com/Mysticial/y-cruncher/blob/master/trunk/Source/PublicLibs/BasicLibs/Memory/AlignedMalloc.cpp
 *
 */

#include <string.h>
#include <stdlib.h>
#include <new>
#include <iostream>
#include <exception>
#include "Common/Cpp/Exceptions.h"
#include "AlignedMalloc.h"

#define PA_ENABLE_MALLOC_CHECKING
//#define PA_ZERO_INITIALIZE

const size_t BUFFER_CHECK_BOT = (size_t)0xea097be64bd0187d;
const size_t BUFFER_CHECK_TOP = (size_t)0xc72bf73f0559cfe4;

namespace PokemonAutomation{


void* aligned_malloc(size_t bytes, size_t alignment){
    if (alignment < sizeof(size_t)){
        alignment = sizeof(size_t);
    }
#ifdef PA_ENABLE_MALLOC_CHECKING
    if ((alignment & (alignment - 1)) != 0){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Alignment must be a power of two.");
    }
#endif

    size_t actual_bytes = bytes + alignment + sizeof(size_t)*4;
    void* free_ptr = malloc(actual_bytes);
    if (free_ptr == nullptr){
        throw std::bad_alloc();
//        return nullptr;
    }
#ifdef PA_ZERO_INITIALIZE
    memset(free_ptr, 0, actual_bytes);
#endif
    size_t free_address = (size_t)free_ptr;
    size_t min_ret_address = free_address + sizeof(size_t)*3;

    //  Align
    size_t ret_address = min_ret_address;
    ret_address &= ~(size_t)(alignment - 1);
    ret_address += alignment;

    size_t* ret = (size_t*)ret_address;
    ret[-3] = free_address;

#ifdef PA_ENABLE_MALLOC_CHECKING
    ret[-2] = bytes;
    ret[-1] = BUFFER_CHECK_BOT;
    memcpy((char*)ret + bytes, &BUFFER_CHECK_TOP, sizeof(size_t));
#endif

    return ret;
}
//  Report a fatal error and crash so the unhandled exception filter can write
//  a minidump, then terminate. Same pattern as
//  LifetimeSanitizer::terminate_with_dump(): a plain std::terminate() (abort())
//  exits without dispatching the crash handler's dump, but an access violation
//  reaches it.
[[noreturn]] void terminate_with_dump(){
    //  Force an access violation so the unhandled exception filter runs and
    //  writes the minidump. Streaming a null pointer, as
    //  LifetimeSanitizer::terminate_with_dump() does, does not reliably crash:
    //  some standard libraries just set a fail bit instead of dereferencing.
    *(volatile int*)nullptr = 0;
    std::terminate();  //  Unreachable; terminate anyway if the crash was swallowed.
}

void aligned_free(void* ptr) noexcept{
    if (ptr == nullptr){
        return;
    }

    check_aligned_ptr(ptr);

    size_t* ret = (size_t*)ptr;
    size_t free_int = ret[-3];

    ptr = (void*)free_int;
    free(ptr);
}
void check_aligned_ptr(const void* ptr) noexcept{
#ifdef PA_ENABLE_MALLOC_CHECKING
    if (ptr == nullptr){
        return;
    }

    const size_t* ret = (const size_t*)ptr;
//    size_t free_int = ret[-3];

    size_t bytes = ret[-2];
    size_t check = ret[-1];
    if (check != BUFFER_CHECK_BOT){
        //  An underrun/overrun is unrecoverable: report it, then crash so the
        //  installed crash handler (ProgramDumper's unhandled exception filter,
        //  see CommonFramework/ErrorReports/ProgramDumper_Windows.tpp) can write
        //  a minidump before the process dies. std::terminate() alone would not
        //  reach that filter (abort() exits without dispatching it), so force
        //  the access violation first, the same way LifetimeSanitizer does.
        std::cout << "Memory buffer has been underrun: " << ptr << std::endl;
        terminate_with_dump();
    }
    memcpy(&check, (const char*)ptr + bytes, sizeof(size_t));
    if (check != BUFFER_CHECK_TOP){
        std::cout << "Memory buffer has been overrun: " << ptr << std::endl;
        terminate_with_dump();
    }
#endif
}


}
