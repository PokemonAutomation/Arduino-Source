/*  Image Filters RGB32 Euclidean (arm64 NEON with UDOT)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  kernels of Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON.h with UDOT.
 *
 */

#ifdef PA_AutoDispatch_arm64_18_DotProd

#include "Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON.h"

namespace PokemonAutomation{
namespace Kernels{


size_t filter_rgb32_euclidean_ARM64_NEON_DotProd(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
){
    return filter_rgb32_euclidean_ARM64_NEON<true>(
        in, in_bytes_per_row, width, height,
        out, out_bytes_per_row,
        replacement, replace_color_within_range,
        expected, max_euclidean_distance
    );
}
size_t to_blackwhite_rgb32_euclidean_ARM64_NEON_DotProd(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
){
    return to_blackwhite_rgb32_euclidean_ARM64_NEON<true>(
        in, in_bytes_per_row, width, height,
        out, out_bytes_per_row,
        in_range_black,
        expected, max_euclidean_distance
    );
}



}
}
#endif
