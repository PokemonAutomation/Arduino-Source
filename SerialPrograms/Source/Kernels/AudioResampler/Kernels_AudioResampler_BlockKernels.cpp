/*  Audio Resampler Block Kernels
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Compiler.h"
#include "Common/Cpp/CpuId/CpuId.h"
#include "Kernels_AudioResampler_BlockKernels.h"

namespace PokemonAutomation{
namespace Kernels{
namespace AudioResampler{



BlockKernel get_block_kernel(
    size_t in_sample_rate,
    size_t out_sample_rate
){
#ifdef PA_AutoDispatch_x64_17_Skylake
    if (CPU_CAPABILITY_CURRENT.OK_17_Skylake){
        //  The permute-based kernels handle any tap count. The index delta
        //  within a 16-output group bounds how many input lanes each load
        //  must span: 15 for upsampling (in <= out) and 31 for downsampling
        //  up to 2x. Stronger downsampling falls back to the transpose POC.
        if (in_sample_rate <= out_sample_rate){
            return {run_block128_up_x64_AVX512, 128, 1};
        }
        if (in_sample_rate <= 2 * out_sample_rate){
            return {run_block128_down2_x64_AVX512, 128, 1};
        }
        return {run_block32_tap8_x64_AVX512, 32, 8};
    }
#endif
#ifdef PA_AutoDispatch_x64_13_Haswell
    if (CPU_CAPABILITY_CURRENT.OK_13_Haswell){
        return {run_block16_tap4_x64_FMA3, 16, 4};
    }
#endif
#ifdef PA_AutoDispatch_x64_08_Nehalem
    if (CPU_CAPABILITY_CURRENT.OK_08_Nehalem){
        return {run_block8_tap2_x64_SSE2, 8, 2};
    }
#endif
#ifdef PA_AutoDispatch_arm64_13_NEON
    if (CPU_CAPABILITY_CURRENT.OK_13_NEON){
        //  The byte-permute kernels handle any tap count. The index delta
        //  within a 4-output group bounds how many input lanes each load
        //  must span: 3 for upsampling (in <= out) and 7 for downsampling
        //  up to 2x. Stronger downsampling falls back to the 4x4
        //  transpose.
        if (in_sample_rate <= out_sample_rate){
            return {run_block32_up_ARM64_NEON, 32, 1};
        }
        if (in_sample_rate <= 2 * out_sample_rate){
            return {run_block32_down2_ARM64_NEON, 32, 1};
        }
        return {run_block8_tap4_ARM64_NEON, 8, 4};
    }
#endif
    return {run_block8_Default, 8, 1};
}



}
}
}
