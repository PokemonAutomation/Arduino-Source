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

//  Packed 4:2:2 has 4 bytes for each 2 pixels.
constexpr size_t PACKED_BYTES_PER_PIXEL = 2;

//  The coefficients are Q6 fixed point. See `YUVCoefficients`.
constexpr int Q6_FRACTION_BITS = 6;


//  The coefficients as bytes for the widening u8 x u8 multiplies, and the biases of
//  `yuv_biases()` as u16 bits. The u16 math wraps, and every result reads back as the
//  right int16 value: `yuv_kernels_are_exact()` checks that none leaves int16.
struct CoefficientsNEON{
    uint8x8_t y_mult;
    uint8x8_t cr_r;
    uint8x8_t cb_g;
    uint8x8_t cr_g;
    uint8x8_t cb_b;
    uint16x8_t r_bias;
    uint16x8_t g_bias;
    uint16x8_t b_bias;

    CoefficientsNEON(const YUVCoefficients& c, const YUVBiases& bias)
        : y_mult(vdup_n_u8((uint8_t)c.y_mult))
        , cr_r  (vdup_n_u8((uint8_t)c.cr_r))
        , cb_g  (vdup_n_u8((uint8_t)c.cb_g))
        , cr_g  (vdup_n_u8((uint8_t)c.cr_g))
        , cb_b  (vdup_n_u8((uint8_t)c.cb_b))
        , r_bias(vdupq_n_u16((uint16_t)bias.r))
        , g_bias(vdupq_n_u16((uint16_t)bias.g))
        , b_bias(vdupq_n_u16((uint16_t)bias.b))
    {}
};


//  The chroma part of each channel for 8 chroma pairs, which the 2 pixels of each pair
//  share. See `yuv_biases()`.
struct ChromaTerms{
    uint16x8_t r;   //  added to the luma
    uint16x8_t g;   //  subtracted from the luma
    int16x8_t b;    //  added to the luma, saturating
};
PA_FORCE_INLINE ChromaTerms compute_chroma_terms(uint8x8_t Cb, uint8x8_t Cr, const CoefficientsNEON& c){
    ChromaTerms ret;
    ret.r = vmlal_u8(c.r_bias, Cr, c.cr_r);
    ret.g = vmlal_u8(vmlal_u8(c.g_bias, Cb, c.cb_g), Cr, c.cr_g);
    ret.b = vreinterpretq_s16_u16(vmlal_u8(c.b_bias, Cb, c.cb_b));
    return ret;
}

//  The R, G, B bytes of 8 pixels.
struct Channels{
    uint8x8_t r;
    uint8x8_t g;
    uint8x8_t b;
};

//  Given the luma bytes of 8 pixels and the chroma terms each one uses, return their
//  channels. vqshrun_n_s16() shifts right by 6 and clamps to [0, 255].
PA_FORCE_INLINE Channels compute_channels(uint8x8_t Y, const ChromaTerms& t, const CoefficientsNEON& c){
    const uint16x8_t luma = vmull_u8(Y, c.y_mult);
    Channels ret;
    ret.r = vqshrun_n_s16(vreinterpretq_s16_u16(vaddq_u16(luma, t.r)), Q6_FRACTION_BITS);
    ret.g = vqshrun_n_s16(vreinterpretq_s16_u16(vsubq_u16(luma, t.g)), Q6_FRACTION_BITS);
    ret.b = vqshrun_n_s16(vqaddq_s16(vreinterpretq_s16_u16(luma), t.b), Q6_FRACTION_BITS);
    return ret;
}

//  Write 16 pixels to "dst" as 0xAARRGGBB, from the channels of the 8 even pixels
//  (0, 2, 4, ...) and the 8 odd pixels (1, 3, 5, ...). Three rounds of zips build
//  [B, G] and [R, A] byte pairs, then whole pixels, then put the even and odd pixels
//  back in row order.
PA_FORCE_INLINE void store16(uint32_t* dst, const Channels& even, const Channels& odd){
    const uint8x16_t alpha = vdupq_n_u8(0xff);

    //  The even pixels in the low half, the odd pixels in the high half.
    const uint8x16_t b = vcombine_u8(even.b, odd.b);
    const uint8x16_t g = vcombine_u8(even.g, odd.g);
    const uint8x16_t r = vcombine_u8(even.r, odd.r);

    const uint16x8_t bg_even = vreinterpretq_u16_u8(vzip1q_u8(b, g));
    const uint16x8_t bg_odd  = vreinterpretq_u16_u8(vzip2q_u8(b, g));
    const uint16x8_t ra_even = vreinterpretq_u16_u8(vzip1q_u8(r, alpha));
    const uint16x8_t ra_odd  = vreinterpretq_u16_u8(vzip2q_u8(r, alpha));

    const uint32x4_t even_0_6  = vreinterpretq_u32_u16(vzip1q_u16(bg_even, ra_even));   //  pixels 0, 2, 4, 6
    const uint32x4_t even_8_14 = vreinterpretq_u32_u16(vzip2q_u16(bg_even, ra_even));   //  pixels 8, 10, 12, 14
    const uint32x4_t odd_1_7   = vreinterpretq_u32_u16(vzip1q_u16(bg_odd, ra_odd));     //  pixels 1, 3, 5, 7
    const uint32x4_t odd_9_15  = vreinterpretq_u32_u16(vzip2q_u16(bg_odd, ra_odd));     //  pixels 9, 11, 13, 15

    vst1q_u32(dst + 0,  vzip1q_u32(even_0_6, odd_1_7));
    vst1q_u32(dst + 4,  vzip2q_u32(even_0_6, odd_1_7));
    vst1q_u32(dst + 8,  vzip1q_u32(even_8_14, odd_9_15));
    vst1q_u32(dst + 12, vzip2q_u32(even_8_14, odd_9_15));
}

//  Write 32 pixels from the luma of their 16 even and 16 odd pixels, and the chroma
//  terms of the first 8 pairs ("low") and the last 8 pairs ("high").
PA_FORCE_INLINE void convert32(
    uint32_t* dst,
    uint8x16_t Y_even, uint8x16_t Y_odd, const ChromaTerms& low, const ChromaTerms& high,
    const CoefficientsNEON& c
){
    store16(dst, compute_channels(vget_low_u8(Y_even), low, c), compute_channels(vget_low_u8(Y_odd), low, c));
    store16(dst + 16, compute_channels(vget_high_u8(Y_even), high, c), compute_channels(vget_high_u8(Y_odd), high, c));
}


template <bool uyvy>
void convert_packed422(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    const CoefficientsNEON c(coefficients, yuv_biases(coefficients));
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
            const uint8x16x4_t pairs = vld4q_u8(s + x * PACKED_BYTES_PER_PIXEL);
            const uint8x16_t Cb = pairs.val[cb_off];
            const uint8x16_t Cr = pairs.val[cr_off];
            convert32(
                d + x,
                pairs.val[y0_off], pairs.val[y1_off],
                compute_chroma_terms(vget_low_u8(Cb), vget_low_u8(Cr), c),
                compute_chroma_terms(vget_high_u8(Cb), vget_high_u8(Cr), c),
                c
            );
        }
        for (size_t x = vector_width; x + 1 < width; x += 2){
            const uint8_t* p = s + x * PACKED_BYTES_PER_PIXEL;
            const int32_t Cb = p[cb_off];
            const int32_t Cr = p[cr_off];
            d[x + 0] = yuv_to_rgb32(p[y0_off], Cb, Cr, coefficients);
            d[x + 1] = yuv_to_rgb32(p[y1_off], Cb, Cr, coefficients);
        }
    }
}


//  Write 32 pixels of each of 2 rows, which share 16 chroma pairs. The chroma terms
//  are computed once for both rows.
PA_FORCE_INLINE void convert32_420(
    uint32_t* d0, uint32_t* d1,
    const uint8_t* y0, const uint8_t* y1, uint8x16_t Cb, uint8x16_t Cr,
    const CoefficientsNEON& c
){
    const ChromaTerms low = compute_chroma_terms(vget_low_u8(Cb), vget_low_u8(Cr), c);
    const ChromaTerms high = compute_chroma_terms(vget_high_u8(Cb), vget_high_u8(Cr), c);
    //  vld2q_u8() splits 32 luma bytes into the even and odd pixels.
    const uint8x16x2_t row0 = vld2q_u8(y0);
    const uint8x16x2_t row1 = vld2q_u8(y1);
    convert32(d0, row0.val[0], row0.val[1], low, high, c);
    convert32(d1, row1.val[0], row1.val[1], low, high, c);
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
    const CoefficientsNEON c(coefficients, yuv_biases(coefficients));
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
            //  vld2q_u8() splits 16 chroma pairs into one vector per channel.
            const uint8x16x2_t chroma = vld2q_u8(uv + x);
            convert32_420(d0 + x, d1 + x, y0 + x, y1 + x, chroma.val[cb_off], chroma.val[cr_off], c);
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
    if (!yuv_kernels_are_exact(coefficients)){
        convert_YUY2_to_RGB32_Default(width, height, src, src_bytes_per_row, dst, dst_bytes_per_row, coefficients);
        return;
    }
    convert_packed422<false>(width, height, src, src_bytes_per_row, dst, dst_bytes_per_row, coefficients);
}
void convert_UYVY_to_RGB32_arm64_NEON(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    if (!yuv_kernels_are_exact(coefficients)){
        convert_UYVY_to_RGB32_Default(width, height, src, src_bytes_per_row, dst, dst_bytes_per_row, coefficients);
        return;
    }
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
    if (!yuv_kernels_are_exact(coefficients)){
        convert_YUV420P_to_RGB32_Default(
            width, height,
            plane_Y, Y_bytes_per_row, plane_U, U_bytes_per_row, plane_V, V_bytes_per_row,
            dst, dst_bytes_per_row, coefficients
        );
        return;
    }
    const CoefficientsNEON c(coefficients, yuv_biases(coefficients));
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    for (size_t r = 0; r + 1 < height; r += 2){
        const uint8_t* y0 = plane_Y + r * Y_bytes_per_row;
        const uint8_t* y1 = y0 + Y_bytes_per_row;
        const uint8_t* u = plane_U + (r >> 1) * U_bytes_per_row;
        const uint8_t* v = plane_V + (r >> 1) * V_bytes_per_row;
        uint32_t* d0 = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);
        uint32_t* d1 = (uint32_t*)((uint8_t*)d0 + dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            convert32_420(d0 + x, d1 + x, y0 + x, y1 + x, vld1q_u8(u + (x >> 1)), vld1q_u8(v + (x >> 1)), c);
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
    if (!yuv_kernels_are_exact(coefficients)){
        convert_NV12_to_RGB32_Default(
            width, height, plane_Y, Y_bytes_per_row, plane_UV, UV_bytes_per_row, swap_chroma,
            dst, dst_bytes_per_row, coefficients
        );
        return;
    }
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
