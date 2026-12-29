/*  Waterfill Core (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_Waterfill_Core_64x8_arm64_NEON_H
#define PokemonAutomation_Kernels_Waterfill_Core_64x8_arm64_NEON_H

#include "Kernels/Kernels_BitScan.h"
#include "Kernels/Kernels_arm64_NEON.h"
#include "Kernels/BinaryMatrix/Kernels_BinaryMatrix_Arch_64x8_arm64_NEON.h"

namespace PokemonAutomation{
namespace Kernels{
namespace Waterfill{


PA_FORCE_INLINE uint64x2_t bit_reverse(uint64x2_t x){
    uint8x16_t r0, r1;

    //  Use byte table lookup to swap the endianness of the two uint64_t
    uint8x16_t x_shuffled = vqtbl1q_u8(vreinterpretq_u8_u64(x), uint8x16_t{7, 6, 5, 4, 3, 2, 1, 0, 15, 14, 13, 12, 11, 10, 9, 8});

    //  If originally one byte in `x` has the order (high to low) h, g, f, e, d, c, b, a:
    //  right shift each byte by 4, r0 has (high to low) 0, 0, 0, 0, h, g, f, e
    r0 = vshrq_n_u8(x_shuffled, 4);
    //  left shift each byte by 4, r1 has (high to low) d, c, b, a, 0, 0, 0, 0
    r1 = vshlq_n_u8(x_shuffled, 4);
    //  after this logical OR in `r1` it is now (high to low) d, c, b, a, h, g, f, e
    r1 = vorrq_u8(r0, r1);

    //  after right shift, r0 now has 0, 0, d, c, b, a, h, g
    r0 = vshrq_n_u8(r1, 2);
    //  after left shift, r1 now has b, a, h, g, f, e, 0, 0
    r1 = vshlq_n_u8(r1, 2);

    //  After logical AND with 0x00110011, r0 has 0, 0, d, c, 0, 0, h, g
    r0 = vandq_u8(r0, vdupq_n_u8(0x33));
    //  After logical AND with 0x11001100, r0 has b, a, 0, 0, f, e, 0, 0
    r1 = vandq_u8(r1, vdupq_n_u8(0xcc));
    //  after logical OR r1 has b, a, d, c, f, e, h, g
    r1 = vorrq_u8(r0, r1);

    r0 = vshrq_n_u8(r1, 1); //  0, b, a, d, c, f, e, h
    r1 = vshlq_n_u8(r1, 1); //  a, d, c, f, e, h, g, 0
    //  logical AND with 0x01010101, r0 has 0, b, 0, d, 0, f, 0, h
    r0 = vandq_u8(r0, vdupq_n_u8(0x55));
    //  logical AND with 0x10101010, r1 has a, 0, c, 0, e, 0, g, 0
    r1 = vandq_u8(r1, vdupq_n_u8(0xaa));
    r1 = vorrq_u8(r0, r1); //  a, b, c, d, e, f, g, h

    return vreinterpretq_u64_u8(r1);
}



struct Waterfill_64x8_arm64_NEON_ProcessedMask{
    uint64x2_t m0, m1, m2, m3; //  Copy of logical OR of the mask `m` and recorded tile `x` bits 
    uint64x2_t b0, b1, b2, b3; //  Bit-reversed copy of m0, m1, m2, m3.
    uint64x2_t t0, t1, t2, t3; //  Transposed masks.
    uint64x2_t f1, f2, f3;      //  Forward-carry mask.
    uint64x2_t r0, r1, r2;      //  Reverse-carry mask.

    PA_FORCE_INLINE Waterfill_64x8_arm64_NEON_ProcessedMask(
        const BinaryTile_64x8_arm64_NEON& m,
        uint64x2_t x0, uint64x2_t x1, uint64x2_t x2, uint64x2_t x3
    ){
        m0 = vorrq_u64(x0, m.vec.val[0]);
        m1 = vorrq_u64(x1, m.vec.val[1]);
        m2 = vorrq_u64(x2, m.vec.val[2]);
        m3 = vorrq_u64(x3, m.vec.val[3]);

        b0 = bit_reverse(m0);
        b1 = bit_reverse(m1);
        b2 = bit_reverse(m2);
        b3 = bit_reverse(m3);

        t0 = m0;
        t1 = m1;
        t2 = m2;
        t3 = m3;
        transpose_u64_2x2_NEON(t0, t1);
        transpose_u64_2x2_NEON(t2, t3);

        //  Forward carry
        uint64x2_t f0 = t0;
        f1 = vandq_u64(f0, t1);
        transpose_u64_2x2_NEON(f0, f1);
        f2 = t2;
        f3 = vandq_u64(f2, t3);
        transpose_u64_2x2_NEON(f2, f3);

        //  Reverse carry
        uint64x2_t r3 = t3;
        r2 = vandq_u64(r3, t2);
        transpose_u64_2x2_NEON(r2, r3);
        r1 = t1;
        r0 = vandq_u64(r1, t0);
        transpose_u64_2x2_NEON(r0, r1);
    }
};



PA_FORCE_INLINE bool keep_going(
    const Waterfill_64x8_arm64_NEON_ProcessedMask& mask,
    uint64x2_t& m0, uint64x2_t& m1, uint64x2_t& m2, uint64x2_t& m3,
    uint64x2_t& x0, uint64x2_t& x1, uint64x2_t& x2, uint64x2_t& x3
){
    m0 = vbicq_u64(mask.m0, x0);
    m1 = vbicq_u64(mask.m1, x1);
    m2 = vbicq_u64(mask.m2, x2);
    m3 = vbicq_u64(mask.m3, x3);

    uint64x2_t r0;

    r0 = vshlq_n_u64(m0, 1);
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m0), vget_low_u64(m1)));
    r0 = vorrq_u64(r0, vcombine_u64(vcreate_u64(0), vget_low_u64(m0)));
    uint64x2_t changed = vandq_u64(r0, x0);

    r0 = vshlq_n_u64(m1, 1);
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m1), vget_low_u64(m2)));
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m0), vget_low_u64(m1)));
    r0 = vandq_u64(r0, x1);
    changed = vorrq_u64(changed, r0);

    r0 = vshlq_n_u64(m2, 1);
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m2), vget_low_u64(m3)));
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m1), vget_low_u64(m2)));
    r0 = vandq_u64(r0, x2);
    changed = vorrq_u64(changed, r0);

    r0 = vshlq_n_u64(m3, 1);
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m3), vcreate_u64(0)));
    r0 = vorrq_u64(r0, vcombine_u64(vget_high_u64(m2), vget_low_u64(m3)));
    r0 = vandq_u64(r0, x3);
    changed = vorrq_u64(changed, r0);

    //  Test if there is 1 bit in `changed`
    return vgetq_lane_u64(changed, 0) | vgetq_lane_u64(changed, 1);
}



PA_FORCE_INLINE void expand_forward(
    const Waterfill_64x8_arm64_NEON_ProcessedMask& mask,
    uint64x2_t& x0, uint64x2_t& x1, uint64x2_t& x2, uint64x2_t& x3
){
    uint64x2_t s0 = vaddq_u64(x0, mask.m0);
    uint64x2_t s1 = vaddq_u64(x1, mask.m1);
    uint64x2_t s2 = vaddq_u64(x2, mask.m2);
    uint64x2_t s3 = vaddq_u64(x3, mask.m3);

    s0 = vbicq_u64(mask.m0, s0);
    s1 = vbicq_u64(mask.m1, s1);
    s2 = vbicq_u64(mask.m2, s2);
    s3 = vbicq_u64(mask.m3, s3);

    x0 = vorrq_u64(x0, s0);
    x1 = vorrq_u64(x1, s1);
    x2 = vorrq_u64(x2, s2);
    x3 = vorrq_u64(x3, s3);
}
PA_FORCE_INLINE void expand_reverse(uint64x2_t m, uint64x2_t b, uint64x2_t& x){
    uint64x2_t s = bit_reverse(vaddq_u64(bit_reverse(x), b));
    s = veorq_u64(s, m);
    s = vandq_u64(s, m);
    x = vorrq_u64(x, s);
}
PA_FORCE_INLINE void expand_reverse(
    const Waterfill_64x8_arm64_NEON_ProcessedMask& mask,
    uint64x2_t& x0, uint64x2_t& x1, uint64x2_t& x2, uint64x2_t& x3
){
    expand_reverse(mask.m0, mask.b0, x0);
    expand_reverse(mask.m1, mask.b1, x1);
    expand_reverse(mask.m2, mask.b2, x2);
    expand_reverse(mask.m3, mask.b3, x3);
}
PA_FORCE_INLINE void expand_vertical(
    const Waterfill_64x8_arm64_NEON_ProcessedMask& mask,
    uint64x2_t& x0, uint64x2_t& x1, uint64x2_t& x2, uint64x2_t& x3
){
    //  Carry across adjacent rows.
    transpose_u64_2x2_NEON(x0, x1);
    transpose_u64_2x2_NEON(x2, x3);
    x0 = vorrq_u64(x0, vandq_u64(x1, mask.t0));
    x1 = vorrq_u64(x1, vandq_u64(x0, mask.t1));
    x2 = vorrq_u64(x2, vandq_u64(x3, mask.t2));
    x3 = vorrq_u64(x3, vandq_u64(x2, mask.t3));
    transpose_u64_2x2_NEON(x0, x1);
    transpose_u64_2x2_NEON(x2, x3);

    //  Carry across groups of 2 rows.
    uint64x1_t x0h = vget_high_u64(x0);
    x1 = vorrq_u64(x1, vandq_u64(vcombine_u64(x0h, x0h), mask.f1));
    uint64x1_t x3l = vget_low_u64(x3);
    x2 = vorrq_u64(x2, vandq_u64(vcombine_u64(x3l, x3l), mask.r2));
    uint64x1_t x1h = vget_high_u64(x1);
    x2 = vorrq_u64(x2, vandq_u64(vcombine_u64(x1h, x1h), mask.f2));
    uint64x1_t x2l = vget_low_u64(x2);
    x1 = vorrq_u64(x1, vandq_u64(vcombine_u64(x2l, x2l), mask.r1));
    uint64x1_t x2h = vget_high_u64(x2);
    x3 = vorrq_u64(x3, vandq_u64(vcombine_u64(x2h, x2h), mask.f3));
    uint64x1_t x1l = vget_low_u64(x1);
    x0 = vorrq_u64(x0, vandq_u64(vcombine_u64(x1l, x1l), mask.r0));
}



struct Waterfill_64x8_arm64_NEON{



//  Do vector-wise logical OR among each SIMD vector
static PA_FORCE_INLINE uint64x2_t vec_or(const BinaryTile_64x8_arm64_NEON& tile){
    uint64x2_t v0 = vorrq_u64(tile.vec.val[0], tile.vec.val[1]);
    uint64x2_t v1 = vorrq_u64(tile.vec.val[2], tile.vec.val[3]);
    return vorrq_u64(v0, v1);
}
//  Do a in-tile row-wise logical OR among each row
static PA_FORCE_INLINE uint64_t row_or(const BinaryTile_64x8_arm64_NEON& tile){
    uint64x2_t v = vec_or(tile);
    return vgetq_lane_u64(v, 0) | vgetq_lane_u64(v, 1);
}


//  Find a one bit in the specified tile.
//  If found, (x, y) are set to its coordinates and returns true.
//  If entire tile is zero, returns false.
static PA_FORCE_INLINE bool find_bit(size_t& x, size_t& y, const BinaryTile_64x8_arm64_NEON& tile){
    //  Check whether there are any 1-bits in the tile:
    uint64x2_t anything = vec_or(tile);
    if ((vgetq_lane_u64(anything, 0) | vgetq_lane_u64(anything, 1)) == 0){
        return false;
    }
    //  Check each tile row:
    for (size_t r = 0; r < 8; r++){
        size_t pos;
        if (trailing_zeros(pos, tile.row(r))){
            x = pos;
            y = r;
            return true;
        }
    }
    return false;
}



//  Finds the boundaries of the one-bits inside the tile.
//  Max values are one past the end.
//  Behavior is undefined if tile is zero.
static PA_FORCE_INLINE void boundaries(
    const BinaryTile_64x8_arm64_NEON& tile,
    size_t& min_x, size_t& max_x,
    size_t& min_y, size_t& max_y
){
    uint64_t all_or = row_or(tile);
    trailing_zeros(min_x, all_or);
    max_x = bitlength(all_or);

    min_y = 0;
    for (size_t c = 0; c < 8; c++){
        if (tile.row(c) != 0){
            min_y = c;
            break;
        }
    }
    max_y = 0;
    for (size_t c = 8; c > 0; c--){
        if (tile.row(c - 1) != 0){
            max_y = c;
            break;
        }
    }
}



//  Count the 1 bits of `tile`, and add up their x and y coordinates within the tile into
//  `sum_xcoord` and `sum_ycoord`. Return the count. Waterfill uses the sums to find the
//  center of gravity of an object, e.g. a tile whose only 1 bits are in row y = 2, as
//  0b1010, has 2 bits, an x sum of 1 + 3 = 4 and a y sum of 2 + 2 = 4.
//
//  How it works, for each byte of the tile:
//    - `vcntq_u8()` counts its 1 bits: `count`.
//    - Two table lookups, one per nibble, add up the positions of its 1 bits within the
//      byte (0 to 7): `positions`.
//  A bit's x is 8 * (index of its byte in the row) + its position in the byte, and its y is
//  its row. So, adding over the bytes, with b = the index of the byte in its row:
//    count of 1 bits = sum of count
//    sum of x        = sum of (8 * b * count + positions)
//    sum of y        = sum of (row * count)
//  These are sums of products of bytes, which UDOT adds 16 at a time
//  (`dot_accumulate_arm64_NEON()`). With UDOT this is 3.3x to 3.7x faster than adding up
//  the bits pair by pair, which this replaced, and 1.7x to 1.9x faster without UDOT (M1 Max,
//  and Cortex-X925 with GCC). A whole waterfill gets about 1.15x faster.
template <bool DOTPROD>
static PA_FORCE_INLINE uint64_t popcount_sumcoord_arm64_NEON(
    uint64_t& sum_xcoord, uint64_t& sum_ycoord,
    const BinaryTile_64x8_arm64_NEON& tile
){
    //  Sum of the positions of the 1 bits of a low nibble, e.g. 0b1010 -> 1 + 3 = 4.
    const uint8x16_t POSITIONS_LOW = uint8x16_t{0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6};
    //  Same for a high nibble, whose bits are at positions 4 to 7, e.g. 0b1010 -> 5 + 7 = 12.
    const uint8x16_t POSITIONS_HIGH = uint8x16_t{0, 4, 5, 9, 6, 10, 11, 15, 7, 11, 12, 16, 13, 17, 18, 22};
    //  8 * (index of the byte in its row). Each vector holds 2 rows of 8 bytes.
    const uint8x16_t X_WEIGHTS = uint8x16_t{0, 8, 16, 24, 32, 40, 48, 56, 0, 8, 16, 24, 32, 40, 48, 56};
    //  The row of each byte: rows 0 and 1 in the first vector, 2 and 3 in the next, etc.
    uint8x16_t y_weights = uint8x16_t{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1};

    //  At most 512 bits with x < 64 and y < 8, so no lane can overflow.
    uint32x4_t count = vdupq_n_u32(0);
    uint32x4_t sum_x = vdupq_n_u32(0);
    uint32x4_t sum_y = vdupq_n_u32(0);
    for (size_t c = 0; c < 4; c++){
        uint8x16_t bits = vreinterpretq_u8_u64(tile.vec.val[c]);
        uint8x16_t bit_count = vcntq_u8(bits);
        uint8x16_t positions = vaddq_u8(
            vqtbl1q_u8(POSITIONS_LOW, vandq_u8(bits, vdupq_n_u8(0x0f))),
            vqtbl1q_u8(POSITIONS_HIGH, vshrq_n_u8(bits, 4))
        );
        count = sum_accumulate_arm64_NEON<DOTPROD>(count, bit_count);
        sum_x = dot_accumulate_arm64_NEON<DOTPROD>(sum_x, bit_count, X_WEIGHTS);
        sum_x = sum_accumulate_arm64_NEON<DOTPROD>(sum_x, positions);
        sum_y = dot_accumulate_arm64_NEON<DOTPROD>(sum_y, bit_count, y_weights);
        y_weights = vaddq_u8(y_weights, vdupq_n_u8(2));
    }
    sum_xcoord = vaddvq_u32(sum_x);
    sum_ycoord = vaddvq_u32(sum_y);
    return vaddvq_u32(count);
}
static PA_FORCE_INLINE uint64_t popcount_sumcoord(
    uint64_t& sum_xcoord, uint64_t& sum_ycoord,
    const BinaryTile_64x8_arm64_NEON& tile
){
    return popcount_sumcoord_arm64_NEON<false>(sum_xcoord, sum_ycoord, tile);
}



//  Run Waterfill algorithm on mask "m" with starting point "x".
//  Save result back into "x". Clear bits of object from "m".
static PA_FORCE_INLINE void waterfill_expand(BinaryTile_64x8_arm64_NEON& m, BinaryTile_64x8_arm64_NEON& x){
    uint64x2_t x0 = x.vec.val[0];
    uint64x2_t x1 = x.vec.val[1];
    uint64x2_t x2 = x.vec.val[2];
    uint64x2_t x3 = x.vec.val[3];

    Waterfill_64x8_arm64_NEON_ProcessedMask mask(m, x0, x1, x2, x3);
    expand_forward(mask, x0, x1, x2, x3);

    uint64x2_t m0, m1, m2, m3;
    do{
        expand_vertical(mask, x0, x1, x2, x3);
        expand_reverse(mask, x0, x1, x2, x3);
        expand_forward(mask, x0, x1, x2, x3);
    }while (keep_going(
        mask,
        m0, m1, m2, m3,
        x0, x1, x2, x3
    ));
    x.vec.val[0] = x0;
    x.vec.val[1] = x1;
    x.vec.val[2] = x2;
    x.vec.val[3] = x3;
    m.vec.val[0] = m0;
    m.vec.val[1] = m1;
    m.vec.val[2] = m2;
    m.vec.val[3] = m3;
}



//  Touch the edge of "tile" with the specified border.
//  Returns true if "tile" has changed and needs to be updated.
static PA_FORCE_INLINE bool waterfill_touch_top(
    const BinaryTile_64x8_arm64_NEON& mask,
    BinaryTile_64x8_arm64_NEON& tile,
    const BinaryTile_64x8_arm64_NEON& border
){
    uint64_t available = mask.top() & ~tile.top();
    uint64_t new_bits = available & border.bottom();
    if (new_bits == 0){
        return false;
    }
    tile.top() |= new_bits;
    return true;
}
static PA_FORCE_INLINE bool waterfill_touch_bottom(
    const BinaryTile_64x8_arm64_NEON& mask,
    BinaryTile_64x8_arm64_NEON& tile,
    const BinaryTile_64x8_arm64_NEON& border
){
    uint64_t available = mask.bottom() & ~tile.bottom();
    uint64_t new_bits = available & border.top();
    if (new_bits == 0){
        return false;
    }
    tile.bottom() |= new_bits;
    return true;
}
static PA_FORCE_INLINE bool waterfill_touch_left(
    const BinaryTile_64x8_arm64_NEON& mask,
    BinaryTile_64x8_arm64_NEON& tile,
    const BinaryTile_64x8_arm64_NEON& border
){
    uint64x2_t changed = vreinterpretq_u64_u8(vdupq_n_u8(0));
    for (size_t c = 0; c < 4; c++){
        uint64x2_t available = vbicq_u64(mask.vec.val[c], tile.vec.val[c]);
        uint64x2_t new_bits = vandq_u64(available, vshrq_n_u64(border.vec.val[c], 63));
        changed = vorrq_u64(changed, new_bits);
        tile.vec.val[c] = vorrq_u64(tile.vec.val[c], new_bits);
    }
    //  Test if there is 1 bit in `changed`
    return vgetq_lane_u64(changed, 0) | vgetq_lane_u64(changed, 1);
}
static PA_FORCE_INLINE bool waterfill_touch_right(
    const BinaryTile_64x8_arm64_NEON& mask,
    BinaryTile_64x8_arm64_NEON& tile,
    const BinaryTile_64x8_arm64_NEON& border
){
    uint64x2_t changed = vreinterpretq_u64_u8(vdupq_n_u8(0));
    for (size_t c = 0; c < 4; c++){
        uint64x2_t available = vbicq_u64(mask.vec.val[c], tile.vec.val[c]);
        uint64x2_t new_bits = vandq_u64(available, vshlq_n_u64(border.vec.val[c], 63));
        changed = vorrq_u64(changed, new_bits);
        tile.vec.val[c] = vorrq_u64(tile.vec.val[c], new_bits);
    }
    //  Test if there is 1 bit in `changed`
    return vgetq_lane_u64(changed, 0) | vgetq_lane_u64(changed, 1);
}


};



}
}
}
#endif
