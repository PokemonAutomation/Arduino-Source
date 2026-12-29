/*  Image Filters RGB32 Euclidean (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The arm64 kernels of `filter_rgb32_euclidean()` and `to_blackwhite_rgb32_euclidean()`.
 *  The kernels are templated based on whether they use UDOT, the dot-product instruction.
 *  Two files build them:
 *  - Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON.cpp, without UDOT, for the NEON level.
 *  - Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON_DotProd.cpp, with UDOT, for the DotProd
 *    level.
 *
 */

#ifndef PokemonAutomation_Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON_H
#define PokemonAutomation_Kernels_ImageFilter_RGB32_Euclidean_ARM64_NEON_H

#include <arm_neon.h>
#include "Kernels/Kernels_arm64_NEON.h"
#include "Kernels/ImageFilters/Kernels_ImageFilter_Basic_Routines.h"
#include "Kernels/ImageFilters/Kernels_ImageFilter_Basic_Routines_ARM64_NEON.h"

namespace PokemonAutomation{
namespace Kernels{


//  Test whether pixels are within a Euclidean distance of an expected color: the squared
//  distance of their R, G and B (`rgb32_distance_squared_arm64_NEON()`) must be <= the
//  squared limit, rounded down to an integer. Alpha is ignored.
//  With UDOT (`DOTPROD`), the squared distance takes 3 instructions instead of 7, which
//  makes `filter_rgb32_euclidean()` about 1.25x faster on large images on an M1 Max, and
//  1.2x to 1.4x faster on a Cortex-X925 with GCC.
template <bool DOTPROD>
class PixelTest_Rgb32Euclidean_ARM64_NEON{
public:
    static const size_t VECTOR_SIZE = 4;
    using Mask = size_t;

public:
    PA_FORCE_INLINE PixelTest_Rgb32Euclidean_ARM64_NEON(
        uint32_t expected_color, double max_euclidean_distance
    )
        : m_expected_color_rgb_u8(vreinterpretq_u8_u32(vdupq_n_u32(expected_color & 0x00ffffff)))
        , m_distance_squared_u32(vdupq_n_u32((uint32_t)(max_euclidean_distance * max_euclidean_distance)))
    {}

    //  Return a mask indicating which lanes are in range.
    PA_FORCE_INLINE uint32x4_t test_word(uint32x4_t& pixel) const{
        uint32x4_t sum_sqr_u32 = rgb32_distance_squared_arm64_NEON<DOTPROD>(pixel, m_expected_color_rgb_u8);

        //  cmp_u32: if each pixel is within the range, its uint32_t in `cmp_u32` is all 1 bits, otherwise, all 0 bits
        return vcleq_u32(sum_sqr_u32, m_distance_squared_u32);
    }

private:
    uint8x16_t m_expected_color_rgb_u8;
    uint32x4_t m_distance_squared_u32;
};



template <bool DOTPROD>
size_t filter_rgb32_euclidean_ARM64_NEON(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
){
    PixelTest_Rgb32Euclidean_ARM64_NEON<DOTPROD> tester(
        expected, max_euclidean_distance
    );
    FilterImage_Rgb32_ARM64_NEON<PixelTest_Rgb32Euclidean_ARM64_NEON<DOTPROD>> filter(
        tester, replacement, replace_color_within_range
    );
    filter_per_pixel(in, in_bytes_per_row, width, height, filter, out, out_bytes_per_row);
    return filter.count();
}
template <bool DOTPROD>
size_t to_blackwhite_rgb32_euclidean_ARM64_NEON(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
){
    PixelTest_Rgb32Euclidean_ARM64_NEON<DOTPROD> tester(
        expected, max_euclidean_distance
    );
    ToBlackWhite_Rgb32_ARM64_NEON<PixelTest_Rgb32Euclidean_ARM64_NEON<DOTPROD>> filter(
        tester, in_range_black
    );
    filter_per_pixel(in, in_bytes_per_row, width, height, filter, out, out_bytes_per_row);
    return filter.count();
}



}
}
#endif
