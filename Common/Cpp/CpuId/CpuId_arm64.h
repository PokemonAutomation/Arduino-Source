/*  CPU ID (arm64)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *
 */

#ifndef PokemonAutomation_CpuId_arm64_H
#define PokemonAutomation_CpuId_arm64_H

#include <stdint.h>

namespace PokemonAutomation{

// The arm64 instruction sets that the kernels can use.
struct CPU_Features{
    CPU_Features& set_to_current();

    // Like the x86 levels, each name has the year the first CPUs of that level shipped.

    // NEON (Advanced SIMD), which every arm64 CPU has. The first arm64 CPU (Apple's A7)
    // shipped in 2013.
    bool OK_13_NEON = false;
};






}
#endif
