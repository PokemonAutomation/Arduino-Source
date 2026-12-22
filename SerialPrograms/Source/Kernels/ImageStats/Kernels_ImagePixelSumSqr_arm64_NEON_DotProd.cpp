/*  Pixel Sum + Sum of Squares (arm64 NEON with UDOT)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Implement `pixel_sum_sqr()` with UDOT.
 * 
 *  There are two NEON kernels:
 *  - `pixel_sum_sqr_arm64_NEON_NoDotProd()` defined in Kernels_ImagePixelSumSqr_arm64_NEON.cpp
 *  - `pixel_sum_sqr_arm64_NEON_DotProd()`, defined in this file and is faster.
 *
 *  How the UDOT kernel gets its speed:
 *  - It loads 16 pixels of each image with plain loads, as four vectors of 4 BGRA pixels.
 *    Loads that split the channels apart (`vld4q_u8()`) are about twice as slow on Apple cores.
 *  - It zeroes the pixels whose alpha in the alpha image is < 128, and sets the alpha byte
 *    of the others to 255. A table lookup (`vqtbl1q_u8()`) sorts the 16 bytes of each vector
 *    by channel: the 4 blue bytes, then green, red and alpha.
 *  - UDOT adds each group of 4 bytes into its own uint32 lane, so one UDOT with 1s adds up
 *    each channel, and counts the pixels (255 each) in the alpha lane. One UDOT of the
 *    bytes with themselves adds up their squares.
 *  - It keeps the per-lane sums across rows and adds them to the 64-bit outputs only
 *    before they could overflow.
 *  - It finishes a row whose width is not a multiple of 16 with one more 16-pixel block
 *    that ends at the end of the row, with the pixels already counted masked out.
 *  It is faster than the kernel without UDOT by 1.6x (1920x1080) to 2.3x (32x24) on an
 *  M1 Max, and by 1.2x to 2.4x on a Cortex-X925 with GCC.
 *
 */

#ifdef PA_AutoDispatch_arm64_18_DotProd

#include <string>
#include <arm_neon.h>
#include "Common/Cpp/Exceptions.h"
#include "Kernels/Kernels_arm64_NEON.h"
#include "Kernels_ImagePixelSumSqr.h"

namespace PokemonAutomation{
namespace Kernels{


void pixel_sum_sqr_Default(
    PixelSums& sums,
    size_t width, size_t height,
    const uint32_t* image, size_t image_bytes_per_row,
    const uint32_t* alpha, size_t alpha_bytes_per_row
);


//  `vqtbl1q_u8(pixels, GROUP_BY_CHANNEL_arm64_NEON)` sorts the bytes of 4 BGRA pixels by
//  channel: B0 B1 B2 B3, G0 G1 G2 G3, R0 R1 R2 R3, A0 A1 A2 A3. UDOT adds bytes 4i to 4i+3
//  into lane i, so lane 0 gets blue, lane 1 green, lane 2 red and lane 3 alpha. The kernel
//  sets the alpha of each pixel that counts to 255, so lane 3 of the sums counts the pixels.
alignas(16) static const uint8_t GROUP_BY_CHANNEL_arm64_NEON[16] = {
    0, 4, 8, 12,    1, 5, 9, 13,    2, 6, 10, 14,   3, 7, 11, 15,
};


//  Values that stay the same for a whole image.
struct PixelSumSqrConstants_arm64_NEON{
    uint8x16_t group_by_channel;    //  GROUP_BY_CHANNEL_arm64_NEON, loaded
    uint8x16_t ones;                //  1 in every byte, to add up bytes with a dot product

    //  The last block of a row ends at the end of the row, so it overlaps the block before.
    //  These masks, one per vector of 4 pixels, keep only its pixels that were not counted
    //  yet: all 1s on those pixels, else 0.
    uint32x4_t tail0, tail1, tail2, tail3;

    PixelSumSqrConstants_arm64_NEON(size_t width)
        : group_by_channel(vld1q_u8(GROUP_BY_CHANNEL_arm64_NEON))
        , ones(vdupq_n_u8(1))
    {
        //  e.g. width = 37: the last block covers pixels 21-36 of the row, and pixels
        //  21-31 were already counted, so only its last 37 % 16 = 5 pixels count.
        uint32x4_t first_new = vdupq_n_u32((uint32_t)(16 - width % 16));
        uint32x4_t index = uint32x4_t{0, 1, 2, 3};
        tail0 = vcgeq_u32(index, first_new);
        index = vaddq_u32(index, vdupq_n_u32(4));
        tail1 = vcgeq_u32(index, first_new);
        index = vaddq_u32(index, vdupq_n_u32(4));
        tail2 = vcgeq_u32(index, first_new);
        index = vaddq_u32(index, vdupq_n_u32(4));
        tail3 = vcgeq_u32(index, first_new);
    }
};


//  Per-lane running sums: lane 0 = blue, 1 = green, 2 = red, 3 = alpha. Alpha is 255 for
//  each pixel that counts, so lane 3 of `sum*` is 255 * the number of those pixels (lane 3
//  of `sqr*` is not used). There is one set per vector of a 16-pixel block, so
//  the UDOTs of a block do not wait on each other. They are kept across rows, and `flush()`
//  adds them to the 64-bit outputs before any lane could overflow.
//  The code uses each member by name, never in a loop: GCC -O2 does not unroll such
//  loops, and then keeps the sums in memory instead of registers.
struct PixelSumSqrSums_arm64_NEON{
    uint32x4_t sum0, sum1, sum2, sum3;  //  sums of the bytes
    uint32x4_t sqr0, sqr1, sqr2, sqr3;  //  sums of their squares

    PA_FORCE_INLINE PixelSumSqrSums_arm64_NEON(){
        clear();
    }
    PA_FORCE_INLINE void clear(){
        sum0 = sum1 = sum2 = sum3 = vdupq_n_u32(0);
        sqr0 = sqr1 = sqr2 = sqr3 = vdupq_n_u32(0);
    }
    PA_FORCE_INLINE void flush(PixelSums& out){
        //  Add the 4 sets, widening to 64 bits: lane 0 of `*_bg` is blue, lane 1 green,
        //  lane 0 of `*_ra` red and lane 1 alpha.
        uint64x2_t sum_bg = vaddq_u64(
            vaddl_u32(vget_low_u32(sum0), vget_low_u32(sum1)),
            vaddl_u32(vget_low_u32(sum2), vget_low_u32(sum3))
        );
        uint64x2_t sum_ra = vaddq_u64(vaddl_high_u32(sum0, sum1), vaddl_high_u32(sum2, sum3));
        uint64x2_t sqr_bg = vaddq_u64(
            vaddl_u32(vget_low_u32(sqr0), vget_low_u32(sqr1)),
            vaddl_u32(vget_low_u32(sqr2), vget_low_u32(sqr3))
        );
        uint64x2_t sqr_ra = vaddq_u64(vaddl_high_u32(sqr0, sqr1), vaddl_high_u32(sqr2, sqr3));
        out.sumB += vgetq_lane_u64(sum_bg, 0);
        out.sumG += vgetq_lane_u64(sum_bg, 1);
        out.sumR += vgetq_lane_u64(sum_ra, 0);
        out.sqrB += vgetq_lane_u64(sqr_bg, 0);
        out.sqrG += vgetq_lane_u64(sqr_bg, 1);
        out.sqrR += vgetq_lane_u64(sqr_ra, 0);
        out.count += vgetq_lane_u64(sum_ra, 1) / 255;
        clear();
    }
};


//  Add 4 pixels to `sum` and `sqr`: those whose alpha in the alpha image is >= 128 (and,
//  for the last block of a row, that are in `tail`).
template <bool TAIL>
PA_FORCE_INLINE void pixel_sum_sqr_arm64_NEON_DotProd_4px(
    uint32x4_t& sum, uint32x4_t& sqr,
    const PixelSumSqrConstants_arm64_NEON& constants, uint32x4_t tail,
    const uint32_t* image, const uint32_t* alpha
){
    //  All 1s on the pixels that count. Alpha >= 128 is the sign bit of the pixel.
    uint32x4_t active = vcltzq_s32(vreinterpretq_s32_u32(vld1q_u32(alpha)));
    if (TAIL){
        active = vandq_u32(active, tail);
    }
    //  Zero the pixels that do not count. Then shift-insert `active` into the alpha bytes,
    //  which become 255 on the pixels that count and stay 0 on the others.
    uint32x4_t pixels = vandq_u32(vld1q_u32(image), active);
    pixels = vsliq_n_u32(pixels, active, 24);
    uint8x16_t channels = vqtbl1q_u8(vreinterpretq_u8_u32(pixels), constants.group_by_channel);
    sum = vdotq_u32(sum, channels, constants.ones);
    sqr = vdotq_u32(sqr, channels, channels);
}

//  Add 16 pixels to `sums`. `TAIL` is for the last block of a row, which only counts its
//  pixels in `constants.tail*`.
template <bool TAIL>
PA_FORCE_INLINE void pixel_sum_sqr_arm64_NEON_DotProd_16px(
    PixelSumSqrSums_arm64_NEON& sums,
    const PixelSumSqrConstants_arm64_NEON& constants,
    const uint32_t* image, const uint32_t* alpha
){
    pixel_sum_sqr_arm64_NEON_DotProd_4px<TAIL>(sums.sum0, sums.sqr0, constants, constants.tail0, image + 0, alpha + 0);
    pixel_sum_sqr_arm64_NEON_DotProd_4px<TAIL>(sums.sum1, sums.sqr1, constants, constants.tail1, image + 4, alpha + 4);
    pixel_sum_sqr_arm64_NEON_DotProd_4px<TAIL>(sums.sum2, sums.sqr2, constants, constants.tail2, image + 8, alpha + 8);
    pixel_sum_sqr_arm64_NEON_DotProd_4px<TAIL>(sums.sum3, sums.sqr3, constants, constants.tail3, image + 12, alpha + 12);
}


void pixel_sum_sqr_arm64_NEON_DotProd(
    PixelSums& sums,
    size_t width, size_t height,
    const uint32_t* image, size_t image_bytes_per_row,
    const uint32_t* alpha, size_t alpha_bytes_per_row
){
    //  The last block of a row starts 16 pixels before its end, so rows need 16 pixels.
    if (width < 16){
        pixel_sum_sqr_Default(
            sums,
            width, height,
            image, image_bytes_per_row,
            alpha, alpha_bytes_per_row
        );
        return;
    }
    //  The same limit as the other versions. This kernel does not need it.
    if (width > 65535){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Width limit exceeded: " + std::to_string(width));
    }

    const PixelSumSqrConstants_arm64_NEON constants(width);
    const size_t full_blocks = width / 16;
    const size_t tail_offset = 16 - width % 16;     //  how far the last block steps back
    const size_t blocks_per_row = full_blocks + (width % 16 != 0);

    //  Each block adds at most 4 products of up to 255^2 to a lane of `sqr*`, so flush the
    //  sums before 2^32 / (4 * 255^2) = 16512 blocks. The other lanes grow slower.
    const size_t MAX_BLOCKS = 16512;
    size_t blocks = 0;

    PixelSumSqrSums_arm64_NEON block_sums;
    for (size_t row = 0; row < height; row++){
        if (blocks + blocks_per_row > MAX_BLOCKS){
            block_sums.flush(sums);
            blocks = 0;
        }
        blocks += blocks_per_row;

        const uint32_t* p = image;
        const uint32_t* a = alpha;
        size_t lc = full_blocks;
        do{
            pixel_sum_sqr_arm64_NEON_DotProd_16px<false>(block_sums, constants, p, a);
            p += 16;
            a += 16;
        }while (--lc);
        if (width % 16){
            pixel_sum_sqr_arm64_NEON_DotProd_16px<true>(
                block_sums, constants, p - tail_offset, a - tail_offset
            );
        }

        image = (const uint32_t*)((const char*)image + image_bytes_per_row);
        alpha = (const uint32_t*)((const char*)alpha + alpha_bytes_per_row);
    }
    block_sums.flush(sums);
}



}
}
#endif
