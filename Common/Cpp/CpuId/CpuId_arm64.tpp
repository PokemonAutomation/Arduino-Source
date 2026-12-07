/*  CPU ID (arm64)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */


#include <stdint.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#else
#include <sys/auxv.h>
#ifndef HWCAP_ASIMDDP
#define HWCAP_ASIMDDP (1 << 20)     // Linux's bit for UDOT, for C libraries that lack the name
#endif
#endif
#include <iostream>

#include "CpuId.h"

namespace PokemonAutomation{

const char* PA_ARCH_STRING = "arm64";


uint64_t detect_NEON()
{
#ifdef __APPLE__
    // https://developer.apple.com/documentation/kernel/1387446-sysctlbyname/determining_instruction_set_characteristics
    // But this developer webpage may be out of date.

    uint64_t available = 0;
    size_t size = sizeof(available);

    // Since certain macOS version "hw.optional.AdvSIMD" no longer works, so to be safe
    // we check all three sysctl attributes.
    if (sysctlbyname("hw.optional.AdvSIMD", &available, &size, NULL, 0) < 0){
        if (sysctlbyname("hw.optional.neon", &available, &size, NULL, 0) < 0){
            if (sysctlbyname("hw.optional.arm.AdvSIMD", &available, &size, NULL, 0) < 0){
                std::cerr << "Error querying ARM SIMD set availability using macOS sysctl API" << std::endl;
                return 0;
            }
        }
    }
    return available;
#else
    // On Linux aarch64, AdvSIMD (NEON) is part of the mandatory ARMv8-A baseline,
    // so it is always available.
    return 1;
#endif
}

// Return whether the CPU has the dot-product instructions of ARMv8.2 (UDOT and SDOT).
// - Linux lists the CPU's features as bits in the auxiliary vector, which `getauxval()`
//   reads. HWCAP_ASIMDDP is the bit for these instructions, shown as "asimddp" in the
//   "Features" line of /proc/cpuinfo.
// - macOS reports them as "hw.optional.arm.FEAT_DotProd" (since macOS 12). Every Apple
//   Silicon CPU has them.
bool detect_DotProd(){
#ifdef __APPLE__
    int available = 0;
    size_t size = sizeof(available);
    if (sysctlbyname("hw.optional.arm.FEAT_DotProd", &available, &size, NULL, 0) < 0){
        return false;
    }
    return available != 0;
#else
    return (getauxval(AT_HWCAP) & HWCAP_ASIMDDP) != 0;
#endif
}

CPU_Features& CPU_Features::set_to_current(){
    OK_13_NEON = detect_NEON() > 0;
    OK_18_DotProd = OK_13_NEON && detect_DotProd();
    return *this;
}

CPU_Features make_13_NEON(){
    CPU_Features ret;

    ret.OK_13_NEON = true;
    return ret;
}

// The CPU feature we use in the program will be C++ only, no SIMD
const CPU_Features CPU_CAPABILITY_NOTHING;

// The CPU feature we use in the program will be the Arm NEON SIMD instruction set
const CPU_Features CPU_CAPABILITY_13_NEON = make_13_NEON();

#ifdef PA_AutoDispatch_arm64_18_DotProd
CPU_Features make_18_DotProd(){
    CPU_Features ret;

    ret.OK_13_NEON = true;
    ret.OK_18_DotProd = true;
    return ret;
}

// The CPU feature we use in the program will be NEON plus the dot-product instructions
// (UDOT and SDOT).
const CPU_Features CPU_CAPABILITY_18_DotProd = make_18_DotProd();
#endif

// The levels that this CPU supports.
const CPU_Features CPU_CAPABILITY_NATIVE = CPU_Features().set_to_current();

const std::vector<CpuCapabilityOption>& AVAILABLE_CAPABILITIES(){
    static const std::vector<CpuCapabilityOption> LIST{
        {"none", "Nothing (C++ Only)",             CPU_CAPABILITY_NOTHING,     true},
        // Old setting "m1-neon" becomes "arm64-neon".
#ifdef PA_AutoDispatch_arm64_18_DotProd
        {
            "arm64-neon-no-dotprod", "arm64 NEON (no DotProd)",
            CPU_CAPABILITY_13_NEON, CPU_CAPABILITY_NATIVE.OK_13_NEON
        },
        {
            "arm64-neon", "arm64 NEON (with DotProd)",
            CPU_CAPABILITY_18_DotProd, CPU_CAPABILITY_NATIVE.OK_18_DotProd
        },
#else
        {"arm64-neon", "arm64 NEON",               CPU_CAPABILITY_13_NEON,     CPU_CAPABILITY_NATIVE.OK_13_NEON},
#endif
    };
    return LIST;
}




}


