/*  YUV Conversion (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef PA_AutoDispatch_arm64_13_NEON

#include <arm_neon.h>
#include "Common/Compiler.h"
#include "Kernels_YUVConversion_Core.h"

namespace PokemonAutomation{
namespace Kernels{
namespace{


//  Each vector loop iteration loads 16 chroma pairs, which cover 32 pixels.
constexpr size_t PIXELS_PER_ITERATION = 32;

//  The coefficients are Q6 fixed point. See `YUVCoefficients`.
constexpr int Q6_FRACTION_BITS = 6;


struct CoefficientsNEON{
    uint8x8_t y_offset;
    int16x8_t y_mult;
    int16x8_t cr_r;
    int16x8_t cb_g;
    int16x8_t cr_g;
    int16x8_t cb_b;

    CoefficientsNEON(const YUVCoefficients& c)
        : y_offset(vdup_n_u8((uint8_t)c.y_offset))
        , y_mult  (vdupq_n_s16(c.y_mult))
        , cr_r    (vdupq_n_s16(c.cr_r))
        , cb_g    (vdupq_n_s16(c.cb_g))
        , cr_g    (vdupq_n_s16(c.cr_g))
        , cb_b    (vdupq_n_s16(c.cb_b))
    {}
};


//  Given 8 raw luma bytes, return (Y - y_offset) * y_mult in s16 lanes.
//  vsubl_u8() wraps Y < y_offset around in u16, which reads back as the correct negative s16.
PA_FORCE_INLINE int16x8_t scale_luma(uint8x8_t Y, const CoefficientsNEON& c){
    return vmulq_s16(vreinterpretq_s16_u16(vsubl_u8(Y, c.y_offset)), c.y_mult);
}

//  Given the scaled luma and the chroma term of one color channel, return the channel's
//  8 bytes. vqrshrun_n_s16() computes (value + 32) >> 6 and clamps it to [0, 255].
PA_FORCE_INLINE uint8x8_t compute_channel_bytes(int16x8_t luma, int16x8_t chroma){
    return vqrshrun_n_s16(vqaddq_s16(luma, chroma), Q6_FRACTION_BITS);
}

//  Given the luma of 8 even pixels (0, 2, 4, ...) and 8 odd pixels (1, 3, 5, ...) of a row,
//  and the 8 chroma pairs that each even and odd pixel pair shares, write the 16 pixels
//  to "dst" as 0xAARRGGBB.
PA_FORCE_INLINE void convert16(
    uint32_t* dst,
    uint8x8_t Y_even, uint8x8_t Y_odd, uint8x8_t Cb, uint8x8_t Cr,
    const CoefficientsNEON& c
){
    const uint8x8_t chroma_center = vdup_n_u8(128);
    const int16x8_t cb = vreinterpretq_s16_u16(vsubl_u8(Cb, chroma_center));
    const int16x8_t cr = vreinterpretq_s16_u16(vsubl_u8(Cr, chroma_center));

    const int16x8_t r_chroma = vmulq_s16(cr, c.cr_r);
    const int16x8_t b_chroma = vmulq_s16(cb, c.cb_b);
    const int16x8_t cb_green = vmulq_s16(cb, c.cb_g);
    const int16x8_t cr_green = vmulq_s16(cr, c.cr_g);

    const int16x8_t luma_even = scale_luma(Y_even, c);
    const int16x8_t luma_odd = scale_luma(Y_odd, c);

    //  G = luma - cb * cb_g - cr * cr_g, with both subtractions saturating.
    const int16x8_t g_even = vqsubq_s16(vqsubq_s16(luma_even, cb_green), cr_green);
    const int16x8_t g_odd = vqsubq_s16(vqsubq_s16(luma_odd, cb_green), cr_green);
    const uint8x8_t g_even_bytes = vqrshrun_n_s16(g_even, Q6_FRACTION_BITS);
    const uint8x8_t g_odd_bytes = vqrshrun_n_s16(g_odd, Q6_FRACTION_BITS);

    //  vzip_u8() puts the even and odd pixels back in row order.
    const uint8x8x2_t r = vzip_u8(compute_channel_bytes(luma_even, r_chroma), compute_channel_bytes(luma_odd, r_chroma));
    const uint8x8x2_t g = vzip_u8(g_even_bytes, g_odd_bytes);
    const uint8x8x2_t b = vzip_u8(compute_channel_bytes(luma_even, b_chroma), compute_channel_bytes(luma_odd, b_chroma));

    //  vst4q_u8() stores byte i of each vector as pixel i: B G R A, little endian 0xAARRGGBB.
    uint8x16x4_t bgra;
    bgra.val[0] = vcombine_u8(b.val[0], b.val[1]);
    bgra.val[1] = vcombine_u8(g.val[0], g.val[1]);
    bgra.val[2] = vcombine_u8(r.val[0], r.val[1]);
    bgra.val[3] = vdupq_n_u8(0xff);
    vst4q_u8((uint8_t*)dst, bgra);
}

//  The same as `convert16()`, for 32 pixels from 16 chroma pairs.
PA_FORCE_INLINE void convert32(
    uint32_t* dst,
    uint8x16_t Y_even, uint8x16_t Y_odd, uint8x16_t Cb, uint8x16_t Cr,
    const CoefficientsNEON& c
){
    convert16(dst, vget_low_u8(Y_even), vget_low_u8(Y_odd), vget_low_u8(Cb), vget_low_u8(Cr), c);
    convert16(dst + 16, vget_high_u8(Y_even), vget_high_u8(Y_odd), vget_high_u8(Cb), vget_high_u8(Cr), c);
}


template <bool uyvy>
void convert_packed422(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    const CoefficientsNEON c(coefficients);
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    //  Byte offsets in each 4-byte pair. YUY2 is Y0 Cb Y1 Cr, UYVY is Cb Y0 Cr Y1.
    constexpr int y0_off = uyvy ? 1 : 0;
    constexpr int cb_off = uyvy ? 0 : 1;
    constexpr int y1_off = uyvy ? 3 : 2;
    constexpr int cr_off = uyvy ? 2 : 3;

    for (size_t r = 0; r < height; r++){
        const uint8_t* s = src + r * src_bytes_per_row;
        uint32_t* d = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            //  vld4q_u8() splits 16 pairs into one vector per byte offset.
            const uint8x16x4_t pairs = vld4q_u8(s + x * 2);
            convert32(
                d + x,
                pairs.val[y0_off], pairs.val[y1_off], pairs.val[cb_off], pairs.val[cr_off],
                c
            );
        }
        for (size_t x = vector_width; x + 1 < width; x += 2){
            const uint8_t* p = s + x * 2;
            const int32_t Cb = p[cb_off];
            const int32_t Cr = p[cr_off];
            d[x + 0] = yuv_to_rgb32(p[y0_off], Cb, Cr, coefficients);
            d[x + 1] = yuv_to_rgb32(p[y1_off], Cb, Cr, coefficients);
        }
    }
}


//  NV12 interleaves the chroma plane as Cb Cr, NV21 as Cr Cb.
template <bool nv21>
void convert_semiplanar420(
    size_t width, size_t height,
    const uint8_t* plane_Y, size_t Y_bytes_per_row,
    const uint8_t* plane_UV, size_t UV_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    const CoefficientsNEON c(coefficients);
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;
    constexpr size_t cb_off = nv21 ? 1 : 0;
    constexpr size_t cr_off = nv21 ? 0 : 1;

    for (size_t r = 0; r + 1 < height; r += 2){
        const uint8_t* y0 = plane_Y + r * Y_bytes_per_row;
        const uint8_t* y1 = y0 + Y_bytes_per_row;
        const uint8_t* uv = plane_UV + (r >> 1) * UV_bytes_per_row;
        uint32_t* d0 = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);
        uint32_t* d1 = (uint32_t*)((uint8_t*)d0 + dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            //  vld2q_u8() splits 16 chroma pairs into one vector per channel,
            //  and 32 luma bytes into the even and odd pixels.
            const uint8x16x2_t chroma = vld2q_u8(uv + x);
            const uint8x16x2_t row0 = vld2q_u8(y0 + x);
            const uint8x16x2_t row1 = vld2q_u8(y1 + x);
            convert32(d0 + x, row0.val[0], row0.val[1], chroma.val[cb_off], chroma.val[cr_off], c);
            convert32(d1 + x, row1.val[0], row1.val[1], chroma.val[cb_off], chroma.val[cr_off], c);
        }
        for (size_t x = vector_width; x + 1 < width; x += 2){
            const int32_t Cb = uv[x + cb_off];
            const int32_t Cr = uv[x + cr_off];
            d0[x + 0] = yuv_to_rgb32(y0[x + 0], Cb, Cr, coefficients);
            d0[x + 1] = yuv_to_rgb32(y0[x + 1], Cb, Cr, coefficients);
            d1[x + 0] = yuv_to_rgb32(y1[x + 0], Cb, Cr, coefficients);
            d1[x + 1] = yuv_to_rgb32(y1[x + 1], Cb, Cr, coefficients);
        }
    }
}


}



void convert_YUY2_to_RGB32_arm64_NEON(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    convert_packed422<false>(width, height, src, src_bytes_per_row, dst, dst_bytes_per_row, coefficients);
}
void convert_UYVY_to_RGB32_arm64_NEON(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    convert_packed422<true>(width, height, src, src_bytes_per_row, dst, dst_bytes_per_row, coefficients);
}

void convert_YUV420P_to_RGB32_arm64_NEON(
    size_t width, size_t height,
    const uint8_t* plane_Y, size_t Y_bytes_per_row,
    const uint8_t* plane_U, size_t U_bytes_per_row,
    const uint8_t* plane_V, size_t V_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    const CoefficientsNEON c(coefficients);
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    for (size_t r = 0; r + 1 < height; r += 2){
        const uint8_t* y0 = plane_Y + r * Y_bytes_per_row;
        const uint8_t* y1 = y0 + Y_bytes_per_row;
        const uint8_t* u = plane_U + (r >> 1) * U_bytes_per_row;
        const uint8_t* v = plane_V + (r >> 1) * V_bytes_per_row;
        uint32_t* d0 = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);
        uint32_t* d1 = (uint32_t*)((uint8_t*)d0 + dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            const uint8x16_t Cb = vld1q_u8(u + (x >> 1));
            const uint8x16_t Cr = vld1q_u8(v + (x >> 1));
            //  vld2q_u8() splits 32 luma bytes into the even and odd pixels.
            const uint8x16x2_t row0 = vld2q_u8(y0 + x);
            const uint8x16x2_t row1 = vld2q_u8(y1 + x);
            convert32(d0 + x, row0.val[0], row0.val[1], Cb, Cr, c);
            convert32(d1 + x, row1.val[0], row1.val[1], Cb, Cr, c);
        }
        for (size_t x = vector_width; x + 1 < width; x += 2){
            const int32_t Cb = u[x >> 1];
            const int32_t Cr = v[x >> 1];
            d0[x + 0] = yuv_to_rgb32(y0[x + 0], Cb, Cr, coefficients);
            d0[x + 1] = yuv_to_rgb32(y0[x + 1], Cb, Cr, coefficients);
            d1[x + 0] = yuv_to_rgb32(y1[x + 0], Cb, Cr, coefficients);
            d1[x + 1] = yuv_to_rgb32(y1[x + 1], Cb, Cr, coefficients);
        }
    }
}

void convert_NV12_to_RGB32_arm64_NEON(
    size_t width, size_t height,
    const uint8_t* plane_Y, size_t Y_bytes_per_row,
    const uint8_t* plane_UV, size_t UV_bytes_per_row,
    bool swap_chroma,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    if (swap_chroma){
        convert_semiplanar420<true>(
            width, height, plane_Y, Y_bytes_per_row, plane_UV, UV_bytes_per_row,
            dst, dst_bytes_per_row, coefficients
        );
    }else{
        convert_semiplanar420<false>(
            width, height, plane_Y, Y_bytes_per_row, plane_UV, UV_bytes_per_row,
            dst, dst_bytes_per_row, coefficients
        );
    }
}



}
}
#endif
