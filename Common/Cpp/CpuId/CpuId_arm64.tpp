/*  CPU ID (arm64)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */


#include <stdint.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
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

CPU_Features& CPU_Features::set_to_current(){
    OK_13_NEON = detect_NEON() > 0;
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

// The levels that this CPU supports.
const CPU_Features CPU_CAPABILITY_NATIVE = CPU_Features().set_to_current();

const std::vector<CpuCapabilityOption>& AVAILABLE_CAPABILITIES(){
    static const std::vector<CpuCapabilityOption> LIST{
        {"none", "Nothing (C++ Only)",             CPU_CAPABILITY_NOTHING,     true},
        // Old setting "m1-neon" becomes "arm64-neon".
        {"arm64-neon", "arm64 NEON",               CPU_CAPABILITY_13_NEON,     CPU_CAPABILITY_NATIVE.OK_13_NEON},
    };
    return LIST;
}




}


