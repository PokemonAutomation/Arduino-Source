/*  Sum of Squares of Deviation (arm64 NEON with UDOT)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Template instantiation for the `sum_sqr_deviation()` kernel that uses DotProd.
 *  The kernel template is defined in Kernels_ImagePixelSumSqrDev_arm64_NEON.h.
 *
 */

#ifdef PA_AutoDispatch_arm64_18_DotProd

#include "Kernels_ImagePixelSumSqrDev_arm64_NEON.h"

namespace PokemonAutomation{
namespace Kernels{


template <SumSquareMode mode>
void sum_sqr_deviation_arm64_NEON_DotProd(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
){
    sum_sqr_deviation_arm64_NEON<mode, true>(
        count, sumsqrs,
        width, height,
        ref, ref_bytes_per_line,
        img, img_bytes_per_line,
        background
    );
}


template
void sum_sqr_deviation_arm64_NEON_DotProd<SumSquareMode::REFERENCE_ALPHA>(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);
template
void sum_sqr_deviation_arm64_NEON_DotProd<SumSquareMode::USE_BACKGROUND>(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);
template
void sum_sqr_deviation_arm64_NEON_DotProd<SumSquareMode::ARBITRATE_ALPHAS>(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);



}
}
#endif
