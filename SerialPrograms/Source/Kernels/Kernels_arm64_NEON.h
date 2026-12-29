/*  Kernels (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_arm64_NEON_H
#define PokemonAutomation_Kernels_arm64_NEON_H

#include <stdint.h>
#include <iostream>
#include <arm_neon.h>
#include "Common/Compiler.h"

namespace PokemonAutomation{
namespace Kernels{

//  Cout the four floats in float32x4_t, separated by " "
inline static void print(const float32x4_t& x){
    union{
        float32x4_t v;
        float s[4];
    };
    v = x;
    for (int i = 0; i < 4; i++){
        std::cout << s[i] << " ";
    }
    std::cout << std::endl;
}

//  Cout the 16 uint8 in uint8x16_t, separated by " "
inline static void print_u8(uint8x16_t x){
    for (int i = 0; i < 16; i++){
        std::cout << (int)x[i] << " ";
    }
    std::cout << std::endl;
}

//  Cout the 8 uint16 in uint16x8_t, separated by " "
inline static void print_u16(const uint16x8_t& x){
    union{
        uint16x8_t v;
        uint16_t s[8];
    };
    v = x;
    for (int i = 0; i < 8; i++){
        std::cout << s[i] << " ";
    }
    std::cout << std::endl;
}

//  Cout the 4 uint32 in uint32x4_t, separated by " "
inline static void print_u32(const uint32x4_t& x){
    union{
        uint32x4_t v;
        uint32_t s[4];
    };
    v = x;
    for (int i = 0; i < 4; i++){
        std::cout << s[i] << " ";
    }
    std::cout << std::endl;
}

//  Cout the 2 uint64 in uint64x2_t, separated by " "
inline static void print_u64(const uint64x2_t& x){
    union{
        uint64x2_t v;
        uint64_t s[2];
    };
    v = x;
    for (int i = 0; i < 2; i++){
        std::cout << s[i] << " ";
    }
    std::cout << std::endl;
}


//  Add all four uint32 together
PA_FORCE_INLINE uint64_t reduce32_arm64_NEON(uint32x4_t x){
    uint64_t ret = vgetq_lane_u32(x, 0);
    ret += vgetq_lane_u32(x, 1);
    ret += vgetq_lane_u32(x, 2);
    ret += vgetq_lane_u32(x, 3);
    return ret;
}

// Create a new uint64x2_t vector from the lower half of r0 and r1 (r1 portion on higher resulting bits),
//  and one new uint64x2_t vector from the upper half of them.
//  Assign r0 to the former, r1 to the letter.
PA_FORCE_INLINE void transpose_u64_2x2_NEON(uint64x2_t& r0, uint64x2_t& r1){
    uint64x1_t r0_l = vget_low_u64(r0);
    uint64x1_t r1_l = vget_low_u64(r1);
    uint64x1_t r0_h = vget_high_u64(r0);
    uint64x1_t r1_h = vget_high_u64(r1);

    r0 = vcombine_u64(r0_l, r1_l);
    r1 = vcombine_u64(r0_h, r1_h);
}



//  Indicate whether the NEON instruction DOT and UDOT are available.
#ifdef __ARM_FEATURE_DOTPROD
constexpr bool DOTPROD_arm64_NEON = true;
#else
constexpr bool DOTPROD_arm64_NEON = false;
#endif


//  Multiply the bytes of `a` and `b` and add the products into the uint32 lanes of `acc`.
//  Each lane gets 4 products, but which ones depends on the path:
//    - With UDOT, lane i gets the products of bytes 4i to 4i+3, e.g. the 4 bytes of pixel i.
//    - The fallback multiplies into 16 bits (u8 * u8 -> u16, so 255^2 fits), then adds pairs
//      of neighboring products into the lanes: lane i gets bytes 2i, 2i+1, 2i+8 and 2i+9.
//  The total over all lanes is the same either way, so use these helpers where only the
//  total counts.
template <bool DOTPROD>
PA_FORCE_INLINE uint32x4_t dot_accumulate_arm64_NEON(uint32x4_t acc, uint8x16_t a, uint8x16_t b){
    static_assert(!DOTPROD || DOTPROD_arm64_NEON, "UDOT needs a build with __ARM_FEATURE_DOTPROD.");
#ifdef __ARM_FEATURE_DOTPROD
    if (DOTPROD){
        return vdotq_u32(acc, a, b);
    }
#endif
    acc = vpadalq_u16(acc, vmull_u8(vget_low_u8(a), vget_low_u8(b)));
    return vpadalq_u16(acc, vmull_high_u8(a, b));
}

//  Add the bytes of `a` into the uint32 lanes of `acc`. This is the same as
//  `dot_accumulate_arm64_NEON<DOTPROD>(acc, a, vdupq_n_u8(1))`, with the same lanes, but the
//  fallback needs no multiplies: it adds the two halves of `a` (bytes i and i+8) into 16-bit
//  lanes, then adds pairs of those into the uint32 lanes.
template <bool DOTPROD>
PA_FORCE_INLINE uint32x4_t sum_accumulate_arm64_NEON(uint32x4_t acc, uint8x16_t a){
    static_assert(!DOTPROD || DOTPROD_arm64_NEON, "UDOT needs a build with __ARM_FEATURE_DOTPROD.");
#ifdef __ARM_FEATURE_DOTPROD
    if (DOTPROD){
        return vdotq_u32(acc, a, vdupq_n_u8(1));
    }
#endif
    return vpadalq_u16(acc, vaddl_u8(vget_low_u8(a), vget_high_u8(a)));
}


//  Return the squared distance between the colors of the 4 pixels in `pixels` and the
//  expected color: dR^2 + dG^2 + dB^2 for each pixel, in its uint32 lane. Alpha is ignored.
//  `expected` is the expected pixel 4 times, with alpha 0: `vdupq_n_u32(color & 0x00ffffff)`.
//  This is the color test of the Euclidean filters `filter_rgb32_euclidean()` and
//  `compress_rgb32_to_binary_euclidean()`.
//  e.g. pixel 0xff102030 (R = 0x10, G = 0x20, B = 0x30) and expected color 0x00131c30
//  (R = 0x13, G = 0x1c, B = 0x30): the differences are 3, 4 and 0, so the distance
//  squared is 9 + 16 + 0 = 25.
template <bool DOTPROD>
PA_FORCE_INLINE uint32x4_t rgb32_distance_squared_arm64_NEON(uint32x4_t pixels, uint8x16_t expected){
    static_assert(!DOTPROD || DOTPROD_arm64_NEON, "UDOT needs a build with __ARM_FEATURE_DOTPROD.");
    //  |pixel - expected| of each byte. The alpha byte becomes the pixel's alpha.
    uint8x16_t diff = vabdq_u8(vreinterpretq_u8_u32(pixels), expected);
#ifdef __ARM_FEATURE_DOTPROD
    if (DOTPROD){
        //  Clear the alpha byte, then UDOT the differences with themselves: each lane gets
        //  the sum of the squares of its pixel's 4 bytes.
        diff = vandq_u8(diff, vreinterpretq_u8_u32(vdupq_n_u32(0x00ffffff)));
        return vdotq_u32(vdupq_n_u32(0), diff, diff);
    }
#endif
    //  Move each channel into a 16-bit lane: G in the low half of each pixel's `g_u16`,
    //  and B and R in the two halves of its `rb_u16` (masking drops alpha). Square them,
    //  then add the halves of each pixel with a pairwise add.
    uint32x4_t diff_u32 = vreinterpretq_u32_u8(diff);
    uint16x8_t g_u16 = vshrq_n_u16(vreinterpretq_u16_u32(vandq_u32(diff_u32, vdupq_n_u32(0x0000ff00))), 8);
    uint16x8_t rb_u16 = vandq_u16(vreinterpretq_u16_u32(diff_u32), vdupq_n_u16(0x00ff));
    uint16x8_t g2_u16 = vmulq_u16(g_u16, g_u16);
    uint16x8_t r2b2_u16 = vmulq_u16(rb_u16, rb_u16);
    return vpadalq_u16(vreinterpretq_u32_u16(g2_u16), r2b2_u16);
}




}
}
#endif
