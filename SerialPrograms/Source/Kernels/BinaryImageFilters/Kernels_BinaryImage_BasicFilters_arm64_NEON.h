/*  Binary Image Basic Filters (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_BinaryImage_BasicFilters_arm64_NEON_H
#define PokemonAutomation_Kernels_BinaryImage_BasicFilters_arm64_NEON_H

#include <cstring>
#include "Kernels/PartialWordAccess/Kernels_PartialWordAccess_arm64_NEON.h"

// #include <iostream>
// using std::cout;
// using std::endl;

namespace PokemonAutomation{
namespace Kernels{

// Change color of an array of pixels based on values from a bitmap that corresponds to the pixel array.
// If `replace_zero_bits` is true, change color of pixels that correspond to 0 bits.
// Otherwise, chagne color of pixels that correspond to 1 bits.
class FilterByMask_arm64_NEON{
public:
    FilterByMask_arm64_NEON(uint32_t replacement, bool replace_zero_bits)
        : m_replacement_u32(vdupq_n_u32(replacement))
        , m_replace_if_zero(replace_zero_bits)
        , m_zeros(vreinterpretq_u32_u8(vdupq_n_u8(0)))
    {}

    // Given 64 bits stored in `uint64_t`, use it to set colors to 64 pixels in `pixels`.
    // If filter constructor parameter `replace_zero_bits` is true, the pixels corresponding to
    // 0-bits are set to color `replacement` (another filter constructor parameter).
    // Otherwise, pixels corresponding to 1-bits are set to the color.
    PA_FORCE_INLINE void filter64(uint64_t bits, uint32_t* pixels) const{
        for (int i = 0; i < 64; i+=16){
            filter16((bits >> i) & 0xFFFF, pixels + i);
        }
    }

    // partial version of filter64(bits, pixels): instead of setting colors to 64 pixels,
    // only setting `count` (count <= 64) pixels.
    PA_FORCE_INLINE void filter64(uint64_t bits, uint32_t* pixels, size_t count) const{
        const size_t count_round_4 = (count / 4) * 4;
        for (size_t i = 0; i < count_round_4; i+=4){
            filter4((bits >> i) & 0xF, pixels + i);
        }
        
        size_t left = count % 4;
        if (left){
            uint32_t buffer[4];
            memcpy(buffer, pixels + count_round_4, sizeof(uint32_t) * left);
            filter4((bits >> count_round_4) & 0xF, buffer);
            memcpy(pixels + count_round_4, buffer, sizeof(uint32_t) * left);
        }
    }

private:
    // Change color in the 8 pixels according to the lowest 4 bits in `bits`
    PA_FORCE_INLINE void filter4(uint64_t bits64, uint32_t* pixels) const{
        // Duplicate 4-bit pattern into four uint16_t places in `bits`
        bits64 *= 0x0001000100010001;
        // convert each uint16_t to be one bit from the lowest four bits in input `bits`
        bits64 &= 0x0008000400020001;

        uint32x4_t pixels_u32 = vld1q_u32(pixels);

        // Load `bits` into simd 64-bit vector register
        uint16x4_t mask_u16 = vcreate_u16(bits64);
        // Expand mask to cover each pixel (uint32_t)
        uint32x4_t mask_u32 = vmovl_u16(mask_u16);
        // Expand mask to be all-1 or all-0 mask for each pixel
        mask_u32 = vcgtq_u32(mask_u32, m_zeros);

        uint32x4_t out_u32;
        if (m_replace_if_zero){
            // bit select intrinsic: 
            // vbslq_u32(a, b, c), for 1 bits in a, choose b; for 0 bits in a, choose c
            out_u32 = vbslq_u32(mask_u32, pixels_u32, m_replacement_u32);
        }else{
            out_u32 = vbslq_u32(mask_u32, m_replacement_u32, pixels_u32);
        }
        vst1q_u32(pixels, out_u32);
    }

    PA_FORCE_INLINE void filter16(uint64_t bits64, uint32_t* pixels) const{
        uint64_t bits_0 = bits64 & 0xF;
        uint64_t bits_1 = (bits64 >> 4) & 0xF;
        uint64_t bits_2 = (bits64 >> 8) & 0xF;
        uint64_t bits_3 = bits64 >> 12;

        // Duplicate 4-bit pattern into four uint16_t places in `bits`
        bits_0 *= 0x0001000100010001;
        // convert each uint16_t to be one bit from the lowest four bits in input `bits`
        bits_0 &= 0x0008000400020001;
        
        bits_1 *= 0x0001000100010001;
        bits_1 &= 0x0008000400020001;

        bits_2 *= 0x0001000100010001;
        bits_2 &= 0x0008000400020001;

        bits_3 *= 0x0001000100010001;
        bits_3 &= 0x0008000400020001;

        uint32x4_t pixels_0_u32 = vld1q_u32(pixels);
        uint32x4_t pixels_1_u32 = vld1q_u32(pixels + 4);
        uint32x4_t pixels_2_u32 = vld1q_u32(pixels + 8);
        uint32x4_t pixels_3_u32 = vld1q_u32(pixels + 12);

        // Load `bits` into simd 64-bit vector register
        uint16x4_t mask_0_u16x4 = vcreate_u16(bits_0);
        uint16x4_t mask_1_u16x4 = vcreate_u16(bits_1);
        uint16x4_t mask_2_u16x4 = vcreate_u16(bits_2);
        uint16x4_t mask_3_u16x4 = vcreate_u16(bits_3);
        // Expand mask to cover each pixel (uint32_t)
        uint32x4_t mask_0_u32 = vmovl_u16(mask_0_u16x4);
        uint32x4_t mask_1_u32 = vmovl_u16(mask_1_u16x4);
        uint32x4_t mask_2_u32 = vmovl_u16(mask_2_u16x4);
        uint32x4_t mask_3_u32 = vmovl_u16(mask_3_u16x4);
        // Expand mask to be all-1 or all-0 mask for each pixel
        mask_0_u32 = vcgtq_u32(mask_0_u32, m_zeros);
        mask_1_u32 = vcgtq_u32(mask_1_u32, m_zeros);
        mask_2_u32 = vcgtq_u32(mask_2_u32, m_zeros);
        mask_3_u32 = vcgtq_u32(mask_3_u32, m_zeros);

        uint32x4_t out_0_u32, out_1_u32, out_2_u32, out_3_u32;
        if (m_replace_if_zero){
            // bit select intrinsic: 
            // vbslq_u32(a, b, c), for 1 bits in a, choose b; for 0 bits in a, choose c
            out_0_u32 = vbslq_u32(mask_0_u32, pixels_0_u32, m_replacement_u32);
            out_1_u32 = vbslq_u32(mask_1_u32, pixels_1_u32, m_replacement_u32);
            out_2_u32 = vbslq_u32(mask_2_u32, pixels_2_u32, m_replacement_u32);
            out_3_u32 = vbslq_u32(mask_3_u32, pixels_3_u32, m_replacement_u32);
        }else{
            out_0_u32 = vbslq_u32(mask_0_u32, m_replacement_u32, pixels_0_u32);
            out_1_u32 = vbslq_u32(mask_1_u32, m_replacement_u32, pixels_1_u32);
            out_2_u32 = vbslq_u32(mask_2_u32, m_replacement_u32, pixels_2_u32);
            out_3_u32 = vbslq_u32(mask_3_u32, m_replacement_u32, pixels_3_u32);
        }
        vst1q_u32(pixels, out_0_u32);
        vst1q_u32(pixels + 4, out_1_u32);
        vst1q_u32(pixels + 8, out_2_u32);
        vst1q_u32(pixels + 12, out_3_u32);
    }

private:
    const uint32x4_t m_replacement_u32;
    const bool m_replace_if_zero;
    const uint32x4_t m_zeros;
};

//  Pack the results of testing pixels into the bits of a `uint64_t`: bit i is 1 if pixel i
//  passed. The compressors below test 4 pixels at a time, giving one 32-bit lane per pixel
//  that is all 1s if the pixel passed and 0 if not. NEON has no instruction that gathers one
//  bit from each lane, like `_mm_movemask_ps()` on x64. Moving each lane to a general
//  register and shifting its bit into place costs about 3 instructions per pixel. These
//  helpers pack 16 or 64 pixels at once instead:
//  1. `pack_masks_to_bytes16_arm64_NEON()` narrows the lanes of 16 pixels to 16 bytes and
//     keeps in each byte only the bit its pixel has in the output.
//  2. `pack_bytes_to_bits64_arm64_NEON()` adds those bytes together, 64 pixels at once.
//  Speedups on images 64 or more pixels wide, without UDOT:
//  - M1 Max (clang): Range compressor 1.25x, Euclidean compressor 1.3x.
//  - Cortex-X925 (GCC 13): Range compressor 3x to 3.5x, Euclidean compressor 2.1x.

//  Narrow the test results of 16 pixels to 16 bytes, one byte per pixel, ready for
//  `pack_bytes_to_bits64_arm64_NEON()` or `pack_bytes_to_bits16_arm64_NEON()`.
//  `mask0` to `mask3` hold the results of pixels 0-3, 4-7, 8-11 and 12-15, one 32-bit lane
//  per pixel: all 1s if the pixel passed, else 0.
//  Byte i of the result is the bit of pixel i within its output byte: 1 << (i % 8) if
//  the pixel passed, else 0. For example, if only pixels 0, 3 and 9 passed, the bytes are
//  {1, 0, 0, 8, 0, 0, 0, 0,  0, 2, 0, 0, 0, 0, 0, 0}.
PA_FORCE_INLINE uint8x16_t pack_masks_to_bytes16_arm64_NEON(
    uint32x4_t mask0, uint32x4_t mask1, uint32x4_t mask2, uint32x4_t mask3
){
    //  Keep the low half of each lane, twice: 32-bit lanes -> 16-bit -> 8-bit.
    //  `vuzp1q_*(a, b)` returns the even lanes of `a`, then the even lanes of `b`.
    const uint16x8_t mask01 = vuzp1q_u16(vreinterpretq_u16_u32(mask0), vreinterpretq_u16_u32(mask1));
    const uint16x8_t mask23 = vuzp1q_u16(vreinterpretq_u16_u32(mask2), vreinterpretq_u16_u32(mask3));
    const uint8x16_t mask = vuzp1q_u8(vreinterpretq_u8_u16(mask01), vreinterpretq_u8_u16(mask23));
    //  The bytes {1, 2, 4, ..., 128, 1, 2, 4, ..., 128}.
    const uint8x16_t bits = vreinterpretq_u8_u64(vdupq_n_u64(0x8040201008040201));
    return vandq_u8(mask, bits);
}

//  Add the bytes of 64 pixels from `pack_masks_to_bytes16_arm64_NEON()` into one 64-bit
//  word: bit i is 1 if pixel i passed. `bytes0` holds pixels 0-15, `bytes1` pixels 16-31,
//  `bytes2` pixels 32-47 and `bytes3` pixels 48-63.
//  `vpaddq_u8(a, b)` adds neighboring bytes in pairs: first those of `a`, then those of `b`.
//  The 8 bytes that end up in one output byte each have a different bit, so their sum never
//  carries: it is the same as their bitwise OR.
PA_FORCE_INLINE uint64_t pack_bytes_to_bits64_arm64_NEON(
    uint8x16_t bytes0, uint8x16_t bytes1, uint8x16_t bytes2, uint8x16_t bytes3
){
    //  Byte i of `sum01` has pixels 2i and 2i+1. Byte i of `sum23` has pixels 32+2i and 33+2i.
    const uint8x16_t sum01 = vpaddq_u8(bytes0, bytes1);
    const uint8x16_t sum23 = vpaddq_u8(bytes2, bytes3);
    //  Byte i has pixels 4i to 4i+3.
    uint8x16_t sum = vpaddq_u8(sum01, sum23);
    //  Byte i, for i < 8, has pixels 8i to 8i+7.
    sum = vpaddq_u8(sum, sum);
    return vgetq_lane_u64(vreinterpretq_u64_u8(sum), 0);
}

//  Same as `pack_bytes_to_bits64_arm64_NEON()`, for one block of 16 pixels: return their
//  16 bits in the low bits of a `uint64_t`. Used for the whole blocks of 16 pixels in a
//  row's last, partial word.
PA_FORCE_INLINE uint64_t pack_bytes_to_bits16_arm64_NEON(uint8x16_t bytes){
    //  Byte i, for i < 8, has pixels 2i and 2i+1.
    uint8x16_t sum = vpaddq_u8(bytes, bytes);
    //  Byte i, for i < 4, has pixels 4i to 4i+3.
    sum = vpaddq_u8(sum, sum);
    //  Byte i, for i < 2, has pixels 8i to 8i+7.
    sum = vpaddq_u8(sum, sum);
    return vgetq_lane_u16(vreinterpretq_u16_u8(sum), 0);
}

//  Pack the test results of 4 pixels, one 32-bit lane per pixel (all 1s if the pixel
//  passed, else 0), into the low 4 bits of a `uint64_t`: bit i for pixel i. Used for the
//  last 1 to 15 pixels of a row's last, partial word.
PA_FORCE_INLINE uint64_t pack_mask_to_bits4_arm64_NEON(uint32x4_t mask){
    //  Keep only bit i in lane i, then add the 4 lanes.
    PA_ALIGN_STRUCT(16) const uint32_t bit_values[4] = {1, 2, 4, 8};
    return vaddvq_u32(vandq_u32(mask, vld1q_u32(bit_values)));
}



// Compress given pixels buffer (of up to 64-pixel long) into bit map and store in one uint64_t.
// Bit i is 1 if pixel i is within the RGB color range [mins, maxs], checked per channel.
class Compressor_RgbRange_arm64_NEON{
public:
    Compressor_RgbRange_arm64_NEON(uint32_t mins, uint32_t maxs)
        : m_mins_u8(vreinterpretq_u8_u32(vdupq_n_u32(mins)))
        , m_maxs_u8(vreinterpretq_u8_u32(vdupq_n_u32(maxs)))
        , m_zeros(vreinterpretq_u32_u8(vdupq_n_u8(0)))
    {}

    // Convert a row of 64 pixels to bit map fit into uint64_t
    PA_FORCE_INLINE uint64_t convert64(const uint32_t* pixels) const{
        return pack_bytes_to_bits64_arm64_NEON(
            in_range16(pixels),
            in_range16(pixels + 16),
            in_range16(pixels + 32),
            in_range16(pixels + 48)
        );
    }
    // Convert a row of `count` pixels to bit map fit into uint64_t
    // count <= 64
    PA_FORCE_INLINE uint64_t convert64(const uint32_t* pixels, size_t count) const{
        uint64_t bits = 0;
        size_t c = 0;

        for (size_t i = 0; i < count / 16; i++){
            bits |= pack_bytes_to_bits16_arm64_NEON(in_range16(pixels + c)) << c;
            c += 16;
        }

        count %= 16;
        for (size_t i = 0; i < count / 4; i++, c+=4){
            const uint8x16_t pixel = vld1q_u8((const uint8_t*)(pixels + c));
            bits |= pack_mask_to_bits4_arm64_NEON(in_range4(pixel)) << c;
        }
        count %= 4;
        if (count){
            PartialWordAccess_arm64_NEON loader(count * sizeof(uint32_t));
            const uint8x16_t pixel = loader.load(pixels + c);
            const uint64_t mask = ((uint64_t)1 << count) - 1;
            bits |= (pack_mask_to_bits4_arm64_NEON(in_range4(pixel)) & mask) << c;
        }
        return bits;
    }

private:
    // Check if each of four pixels is within the RGB color range.
    // Return one uint32_t lane per pixel: all 1 bits if the pixel is within the range,
    // otherwise all 0 bits.
    PA_FORCE_INLINE uint32x4_t in_range4(const uint8x16_t& pixel) const{
        // Check if mins > pixel per color channel
        uint8x16_t cmp0 = vcgtq_u8(m_mins_u8, pixel);
        // Check if pixel > maxs per color channel
        uint8x16_t cmp1 = vcgtq_u8(pixel, m_maxs_u8);
        // cmp: if mins > pixel or pixel > maxs per color channel
        uint8x16_t cmp = vorrq_u8(cmp0, cmp1);
        // A pixel is within range if none of its channels is out of range
        return vceqq_u32(vreinterpretq_u32_u8(cmp), m_zeros);
    }

    // Check if each of 16 pixels is within the RGB color range.
    // Return one byte per pixel from `pack_masks_to_bytes16_arm64_NEON()`.
    PA_FORCE_INLINE uint8x16_t in_range16(const uint32_t* pixels) const{
        uint8x16x4_t pixelx4 = vld1q_u8_x4((const uint8_t*)pixels);
        return pack_masks_to_bytes16_arm64_NEON(
            in_range4(pixelx4.val[0]),
            in_range4(pixelx4.val[1]),
            in_range4(pixelx4.val[2]),
            in_range4(pixelx4.val[3])
        );
    }

private:
    uint8x16_t m_mins_u8;
    uint8x16_t m_maxs_u8;
    const uint32x4_t m_zeros;
};


// Compress given pixels buffer (of up to 64-pixel long) into bit map and store in one uint64_t.
// Bit i is 1 if the RGB of pixel i is within `max_euclidean_distance` of `expected_color`.
// Alpha is ignored.
class Compressor_RgbEuclidean_arm64_NEON{
public:
    Compressor_RgbEuclidean_arm64_NEON(uint32_t expected_color, double max_euclidean_distance)
        : m_expected_color_rgb_u8(vreinterpretq_u8_u32(vdupq_n_u32(expected_color & 0x00ffffff)))
        , m_distance_squared_u32(vdupq_n_u32((uint32_t)(max_euclidean_distance * max_euclidean_distance)))
    {}

    // Convert a row of 64 pixels to bit map fit into uint64_t
    PA_FORCE_INLINE uint64_t convert64(const uint32_t* pixels) const{
        return pack_bytes_to_bits64_arm64_NEON(
            in_range16(pixels),
            in_range16(pixels + 16),
            in_range16(pixels + 32),
            in_range16(pixels + 48)
        );
    }
    // Convert a row of `count` pixels to bit map fit into uint64_t
    // count <= 64
    PA_FORCE_INLINE uint64_t convert64(const uint32_t* pixels, size_t count) const{
        uint64_t bits = 0;
        size_t c = 0;

        for (size_t i = 0; i < count / 16; i++){
            bits |= pack_bytes_to_bits16_arm64_NEON(in_range16(pixels + c)) << c;
            c += 16;
        }

        count %= 16;
        for (size_t i = 0; i < count / 4; i++, c+=4){
            bits |= pack_mask_to_bits4_arm64_NEON(in_range4(vld1q_u32(pixels + c))) << c;
        }
        count %= 4;
        if (count){
            PartialWordAccess_arm64_NEON loader(count * sizeof(uint32_t));
            const uint32x4_t pixel = vreinterpretq_u32_u8(loader.load(pixels + c));
            const uint64_t mask = ((uint64_t)1 << count) - 1;
            bits |= (pack_mask_to_bits4_arm64_NEON(in_range4(pixel)) & mask) << c;
        }
        return bits;
    }

private:
    // Check if each of four pixels is within the Euclidean distance of the expected color.
    // Return one uint32_t lane per pixel: all 1 bits if the pixel is within the distance,
    // otherwise all 0 bits.
    PA_FORCE_INLINE uint32x4_t in_range4(const uint32x4_t& in_u32) const{
        // subtract the expected values
        uint32x4_t in_dif_u32 = vreinterpretq_u32_u8(vabdq_u8(vreinterpretq_u8_u32(in_u32), m_expected_color_rgb_u8));

        // Get green channel
        uint32x4_t in_g_u32 = vandq_u32(in_dif_u32, vdupq_n_u32(0x0000ff00));
        // Move green channel to the lower end of the 16-bit regions
        uint16x8_t in_g_u16 = vshrq_n_u16(vreinterpretq_u16_u32(in_g_u32), 8);
        // in_rb_u16 contains the red and blue channels. Each channel occupies a 16-bit region
        uint16x8_t in_rb_u16 = vandq_u16(vreinterpretq_u16_u32(in_dif_u32), vdupq_n_u16(0x00ff));

        // Square operation
        uint16x8_t in_g2_u16 = vmulq_u16(in_g_u16, in_g_u16);
        uint16x8_t in_r2b2_u16 = vmulq_u16(in_rb_u16, in_rb_u16);

        uint32x4_t in_g2_u32 = vreinterpretq_u32_u16(in_g2_u16);
        // Use pairwise addition and accumulate to add r2, g2, and b2 together
        uint32x4_t sum_sqr_u32 = vpadalq_u16(in_g2_u32, in_r2b2_u16);

        // If each pixel is within range (sum_sqr <= max_distance_squared), its uint32_t is all 1 bits,
        // otherwise, all 0 bits
        return vcleq_u32(sum_sqr_u32, m_distance_squared_u32);
    }

    // Check if each of 16 pixels is within the Euclidean distance of the expected color.
    // Return one byte per pixel from `pack_masks_to_bytes16_arm64_NEON()`.
    PA_FORCE_INLINE uint8x16_t in_range16(const uint32_t* pixels) const{
        return pack_masks_to_bytes16_arm64_NEON(
            in_range4(vld1q_u32(pixels)),
            in_range4(vld1q_u32(pixels + 4)),
            in_range4(vld1q_u32(pixels + 8)),
            in_range4(vld1q_u32(pixels + 12))
        );
    }

private:
    uint8x16_t m_expected_color_rgb_u8;
    uint32x4_t m_distance_squared_u32;
};



}
}
#endif
