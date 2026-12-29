/*  YUV Conversion (x64 AVX512-VBMI)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The same math as the AVX2 kernels, 64 pixels at a time. VBMI's vpermt2b picks any
 *  byte of 2 vectors, so the kernels load the bytes in memory order and put each
 *  output byte in place in 2 steps, where AVX2 needs 3 rounds of in-lane unpacks.
 *  Packed 4:2:2 uses vpermt2b to split its luma and chroma, and then converts like one
 *  row of 4:2:0.
 *
 */

#include "Common/Cpp/CpuId/CpuId.h"
#ifdef PA_AutoDispatch_x64_19_IceLake

#include <immintrin.h>
#include "Common/Compiler.h"
#include "Kernels_YUVConversion_Core.h"

namespace PokemonAutomation{
namespace Kernels{
namespace{


//  Each vector loop iteration converts 64 pixels of a row.
constexpr size_t PIXELS_PER_ITERATION = 64;

//  Packed 4:2:2 has 4 bytes for each 2 pixels.
constexpr size_t PACKED_BYTES_PER_PIXEL = 2;

//  The coefficients are Q6 fixed point. See `YUVCoefficients`.
constexpr int Q6_FRACTION_BITS = 6;

//  vpermt2b picks from its first vector with indices 0 to 63, and from its second
//  vector with indices 64 to 127.
constexpr uint8_t SECOND_VECTOR = 64;


//  Return a vector whose every 4 bytes are "b0" to "b3", in that order in memory.
//  pmaddubsw multiplies each data byte by the byte at the same place in such a vector,
//  and adds each 2 products.
inline __m512i repeat_bytes(int b0, int b1, int b2, int b3){
    return _mm512_set1_epi32((int32_t)(
        ((uint32_t)(b0 & 0xff) <<  0) | ((uint32_t)(b1 & 0xff) <<  8) |
        ((uint32_t)(b2 & 0xff) << 16) | ((uint32_t)(b3 & 0xff) << 24)
    ));
}


//  The chroma part of each channel, in 16-bit lanes. See `yuv_biases()`.
struct ChromaTerms{
    __m512i r;      //  added to the luma
    __m512i g;      //  subtracted from the luma
    __m512i b;      //  added to the luma, saturating
};

//  The R, G, B values of 32 pixels in 16-bit lanes, in [-512, 511] until packed.
struct Channels{
    __m512i r;
    __m512i g;
    __m512i b;
};
PA_FORCE_INLINE Channels compute_channels(__m512i luma, const ChromaTerms& t){
    Channels ret;
    ret.r = _mm512_srai_epi16(_mm512_add_epi16(luma, t.r), Q6_FRACTION_BITS);
    ret.g = _mm512_srai_epi16(_mm512_sub_epi16(luma, t.g), Q6_FRACTION_BITS);
    ret.b = _mm512_srai_epi16(_mm512_adds_epi16(luma, t.b), Q6_FRACTION_BITS);
    return ret;
}



//  Every layout works on the even pixels (0, 2, 4, ...) and the odd pixels (1, 3, 5, ...)
//  of 64 pixels in separate vectors. Lane k of each is pixel pair k, so each lane of the
//  chroma terms lines up with the pair that uses it, with no duplicating. In 4:2:0 both
//  rows of a pair share them.
//
//  `store64_even_odd()` writes the pixels in 3 steps:
//   1. packus each channel of the even and odd pixels into one vector. Each 128-bit lane
//      gets 8 even pixels and then the 8 odd pixels between them, e.g. lane 0 holds
//      pixels 0, 2, ..., 14, then 1, 3, ..., 15.
//   2. With the indices `blue_green[h]`, vpermt2b picks the B and G bytes of pixels
//      [32h, 32h + 31] in pixel order: B0 G0 B1 G1 ...
//   3. With the indices `pixels[s]`, vpermt2b picks the B and G of pixels [16s, 16s + 15]
//      from step 2, and their R from step 1, in the order B G R A. Each index for A is
//      0xff, which the masked vpermt2b copies as the alpha.
struct StoreIndices{
    __m512i blue_green[2];
    __m512i pixels[4];

    StoreIndices(){
        //  Where pixel "p" of the 64 is after step 1.
        auto packed_index = [](int p){
            const int in_lane = p % 16;
            return (uint8_t)(16 * (p / 16) + (in_lane % 2 == 0 ? in_lane / 2 : 8 + in_lane / 2));
        };
        alignas(64) uint8_t indices[64];
        for (int h = 0; h < 2; h++){
            for (int j = 0; j < 32; j++){
                indices[2 * j + 0] = packed_index(32 * h + j);
                indices[2 * j + 1] = (uint8_t)(SECOND_VECTOR + packed_index(32 * h + j));
            }
            blue_green[h] = _mm512_load_si512(indices);
        }
        for (int s = 0; s < 4; s++){
            for (int j = 0; j < 16; j++){
                const int p = 16 * s + j;
                indices[4 * j + 0] = (uint8_t)(2 * (p % 32));
                indices[4 * j + 1] = (uint8_t)(2 * (p % 32) + 1);
                indices[4 * j + 2] = (uint8_t)(SECOND_VECTOR + packed_index(p));
                indices[4 * j + 3] = 0xff;
            }
            pixels[s] = _mm512_load_si512(indices);
        }
    }
};

//  Bit k is set for byte k of the B, G and R bytes of each 4-byte pixel, and clear
//  for the alpha.
constexpr __mmask64 BGR_BYTES = 0x7777777777777777ull;

//  Write 64 pixels as 0xAARRGGBB from the channels of their 32 even and 32 odd pixels.
//  packus clamps to [0, 255].
PA_FORCE_INLINE void store64_even_odd(
    uint32_t* dst, const Channels& even, const Channels& odd, const StoreIndices& indices
){
    const __m512i b8 = _mm512_packus_epi16(even.b, odd.b);
    const __m512i g8 = _mm512_packus_epi16(even.g, odd.g);
    const __m512i r8 = _mm512_packus_epi16(even.r, odd.r);
    const __m512i bg_0_31  = _mm512_permutex2var_epi8(b8, indices.blue_green[0], g8);
    const __m512i bg_32_63 = _mm512_permutex2var_epi8(b8, indices.blue_green[1], g8);
    _mm512_storeu_si512(dst + 0,  _mm512_mask2_permutex2var_epi8(bg_0_31,  indices.pixels[0], BGR_BYTES, r8));
    _mm512_storeu_si512(dst + 16, _mm512_mask2_permutex2var_epi8(bg_0_31,  indices.pixels[1], BGR_BYTES, r8));
    _mm512_storeu_si512(dst + 32, _mm512_mask2_permutex2var_epi8(bg_32_63, indices.pixels[2], BGR_BYTES, r8));
    _mm512_storeu_si512(dst + 48, _mm512_mask2_permutex2var_epi8(bg_32_63, indices.pixels[3], BGR_BYTES, r8));
}

struct Coefficients{
    __m512i y_mult_even;  //  pmaddubsw on 2 luma bytes: Y_even * y_mult
    __m512i y_mult_odd;   //  pmaddubsw on 2 luma bytes: Y_odd * y_mult
    __m512i r_mult;     //  pmaddubsw on a chroma pair: Cr * cr_r
    __m512i g_mult;     //  pmaddubsw on a chroma pair: Cb * cb_g + Cr * cr_g
    __m512i cb_b;       //  pmullw on Cb
    __m512i r_bias;
    __m512i g_bias;
    __m512i b_bias;
    bool cr_first;      //  The chroma pairs are Cr Cb (NV21) in place of Cb Cr.
    StoreIndices store_indices;

    Coefficients(const YUVCoefficients& c, const YUVBiases& bias, bool p_cr_first)
        : y_mult_even(repeat_bytes(c.y_mult, 0, c.y_mult, 0))
        , y_mult_odd (repeat_bytes(0, c.y_mult, 0, c.y_mult))
        , r_mult(p_cr_first
            ? repeat_bytes(c.cr_r, 0, c.cr_r, 0)
            : repeat_bytes(0, c.cr_r, 0, c.cr_r)
        )
        , g_mult(p_cr_first
            ? repeat_bytes(c.cr_g, c.cb_g, c.cr_g, c.cb_g)
            : repeat_bytes(c.cb_g, c.cr_g, c.cb_g, c.cr_g)
        )
        , cb_b  (_mm512_set1_epi16(c.cb_b))
        , r_bias(_mm512_set1_epi16(bias.r))
        , g_bias(_mm512_set1_epi16(bias.g))
        , b_bias(_mm512_set1_epi16(bias.b))
        , cr_first(p_cr_first)
    {}
};

//  Given 32 chroma pairs in memory order, return their chroma terms. cb_b doesn't fit
//  a signed byte, so B uses pmullw.
PA_FORCE_INLINE ChromaTerms compute_chroma_terms(__m512i chroma_pairs, const Coefficients& c){
    const __m512i Cb = c.cr_first
        ? _mm512_srli_epi16(chroma_pairs, 8)
        : _mm512_and_si512(chroma_pairs, _mm512_set1_epi16(0x00ff));
    ChromaTerms ret;
    ret.r = _mm512_add_epi16(_mm512_maddubs_epi16(chroma_pairs, c.r_mult), c.r_bias);
    ret.g = _mm512_add_epi16(_mm512_maddubs_epi16(chroma_pairs, c.g_mult), c.g_bias);
    ret.b = _mm512_add_epi16(_mm512_mullo_epi16(Cb, c.cb_b), c.b_bias);
    return ret;
}

//  Write 64 pixels of one row, from their 64 luma bytes in memory order.
PA_FORCE_INLINE void convert64(uint32_t* dst, __m512i Y, const ChromaTerms& t, const Coefficients& c){
    store64_even_odd(
        dst,
        compute_channels(_mm512_maddubs_epi16(Y, c.y_mult_even), t),
        compute_channels(_mm512_maddubs_epi16(Y, c.y_mult_odd), t),
        c.store_indices
    );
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
    const Coefficients c(coefficients, yuv_biases(coefficients), nv21);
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
            const ChromaTerms t = compute_chroma_terms(_mm512_loadu_si512(uv + x), c);
            convert64(d0 + x, _mm512_loadu_si512(y0 + x), t, c);
            convert64(d1 + x, _mm512_loadu_si512(y1 + x), t, c);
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


//  64 pixels of packed 4:2:2 are 32 pairs Y0 Cb Y1 Cr (YUY2) or Cb Y0 Cr Y1 (UYVY), in
//  128 bytes. vpermt2b picks their 64 luma bytes, and their 32 chroma pairs as Cb Cr.
template <bool uyvy>
void convert_packed422(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    const Coefficients c(coefficients, yuv_biases(coefficients), false);
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    //  Byte offsets in each 4-byte pair.
    constexpr int y0_off = uyvy ? 1 : 0;
    constexpr int cb_off = uyvy ? 0 : 1;
    constexpr int y1_off = uyvy ? 3 : 2;
    constexpr int cr_off = uyvy ? 2 : 3;

    alignas(64) uint8_t indices[64];
    for (int p = 0; p < 64; p++){
        indices[p] = (uint8_t)(PACKED_BYTES_PER_PIXEL * p + y0_off);
    }
    const __m512i luma_indices = _mm512_load_si512(indices);
    for (int k = 0; k < 32; k++){
        indices[2 * k + 0] = (uint8_t)(4 * k + cb_off);
        indices[2 * k + 1] = (uint8_t)(4 * k + cr_off);
    }
    const __m512i chroma_indices = _mm512_load_si512(indices);

    for (size_t r = 0; r < height; r++){
        const uint8_t* s = src + r * src_bytes_per_row;
        uint32_t* d = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            const uint8_t* pairs = s + x * PACKED_BYTES_PER_PIXEL;
            const __m512i pairs_0_15  = _mm512_loadu_si512(pairs);
            const __m512i pairs_16_31 = _mm512_loadu_si512(pairs + sizeof(__m512i));
            const ChromaTerms t = compute_chroma_terms(
                _mm512_permutex2var_epi8(pairs_0_15, chroma_indices, pairs_16_31), c
            );
            convert64(d + x, _mm512_permutex2var_epi8(pairs_0_15, luma_indices, pairs_16_31), t, c);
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


}



void convert_YUY2_to_RGB32_x64_AVX512VBMI(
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
void convert_UYVY_to_RGB32_x64_AVX512VBMI(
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

void convert_YUV420P_to_RGB32_x64_AVX512VBMI(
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
    const Coefficients c(coefficients, yuv_biases(coefficients), false);
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    //  vpermt2b indices that interleave 32 Cb and 32 Cr into the Cb Cr pairs of NV12.
    alignas(64) uint8_t indices[64];
    for (int k = 0; k < 32; k++){
        indices[2 * k + 0] = (uint8_t)k;
        indices[2 * k + 1] = (uint8_t)(SECOND_VECTOR + k);
    }
    const __m512i interleave = _mm512_load_si512(indices);

    for (size_t r = 0; r + 1 < height; r += 2){
        const uint8_t* y0 = plane_Y + r * Y_bytes_per_row;
        const uint8_t* y1 = y0 + Y_bytes_per_row;
        const uint8_t* u = plane_U + (r >> 1) * U_bytes_per_row;
        const uint8_t* v = plane_V + (r >> 1) * V_bytes_per_row;
        uint32_t* d0 = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);
        uint32_t* d1 = (uint32_t*)((uint8_t*)d0 + dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            //  The upper 32 bytes of U and V are never picked.
            const __m512i U = _mm512_castsi256_si512(_mm256_loadu_si256((const __m256i*)(u + (x >> 1))));
            const __m512i V = _mm512_castsi256_si512(_mm256_loadu_si256((const __m256i*)(v + (x >> 1))));
            const ChromaTerms t = compute_chroma_terms(_mm512_permutex2var_epi8(U, interleave, V), c);
            convert64(d0 + x, _mm512_loadu_si512(y0 + x), t, c);
            convert64(d1 + x, _mm512_loadu_si512(y1 + x), t, c);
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

void convert_NV12_to_RGB32_x64_AVX512VBMI(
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
