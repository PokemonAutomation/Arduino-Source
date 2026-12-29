/*  YUV Conversion (x64 AVX2)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/CpuId/CpuId.h"
#ifdef PA_AutoDispatch_x64_13_Haswell

#include <immintrin.h>
#include "Common/Compiler.h"
#include "Kernels_YUVConversion_Core.h"

namespace PokemonAutomation{
namespace Kernels{
namespace{


//  Each vector loop iteration converts 32 pixels of a row.
constexpr size_t PIXELS_PER_ITERATION = 32;

//  Packed 4:2:2 has 4 bytes for each 2 pixels.
constexpr size_t PACKED_BYTES_PER_PIXEL = 2;

//  The coefficients are Q6 fixed point. See `YUVCoefficients`.
constexpr int Q6_FRACTION_BITS = 6;


//  Return a vector whose every 4 bytes are "b0" to "b3", in that order in memory.
//  pmaddubsw multiplies each data byte by the byte at the same place in such a vector,
//  and adds each 2 products.
inline __m256i repeat_bytes(int b0, int b1, int b2, int b3){
    return _mm256_set1_epi32((int32_t)(
        ((uint32_t)(b0 & 0xff) <<  0) | ((uint32_t)(b1 & 0xff) <<  8) |
        ((uint32_t)(b2 & 0xff) << 16) | ((uint32_t)(b3 & 0xff) << 24)
    ));
}
//  Return a vector whose every 4 bytes are the 16-bit words "w0" and "w1", in that
//  order in memory.
inline __m256i repeat_words(int w0, int w1){
    return _mm256_set1_epi32((int32_t)((uint32_t)(w0 & 0xffff) | ((uint32_t)(w1 & 0xffff) << 16)));
}


//  The chroma part of each channel, in 16-bit lanes. See `yuv_biases()`.
struct ChromaTerms{
    __m256i r;      //  added to the luma
    __m256i g;      //  subtracted from the luma
    __m256i b;      //  added to the luma, saturating
};

//  The R, G, B values of 16 pixels in 16-bit lanes, in [-512, 511] until packed.
struct Channels{
    __m256i r;
    __m256i g;
    __m256i b;
};
PA_FORCE_INLINE Channels compute_channels(__m256i luma, const ChromaTerms& t){
    Channels ret;
    ret.r = _mm256_srai_epi16(_mm256_add_epi16(luma, t.r), Q6_FRACTION_BITS);
    ret.g = _mm256_srai_epi16(_mm256_sub_epi16(luma, t.g), Q6_FRACTION_BITS);
    ret.b = _mm256_srai_epi16(_mm256_adds_epi16(luma, t.b), Q6_FRACTION_BITS);
    return ret;
}



//  4:2:0 works on the even pixels (0, 2, 4, ...) and the odd pixels (1, 3, 5, ...) of a
//  row in separate vectors. Lane k of each is pixel pair k, so each lane of the chroma
//  terms lines up with the pair that uses it, with no duplicating. Both rows share them.
//
//  The kernels load the 16 pairs of 32 pixels in this order, so that
//  `store32_even_odd()` needs no step that crosses the 128-bit lanes:
//      [0, 1, 4, 5, 8, 9, 12, 13 | 2, 3, 6, 7, 10, 11, 14, 15]
//  Each 32-bit unit of a row's luma bytes, or of its chroma pairs, is 2 pairs.
inline __m256i pair_order(){
    return _mm256_setr_epi32(0, 2, 4, 6, 1, 3, 5, 7);
}
PA_FORCE_INLINE __m256i load_in_pair_order(const uint8_t* ptr, __m256i order){
    return _mm256_permutevar8x32_epi32(_mm256_loadu_si256((const __m256i*)ptr), order);
}

//  Write 32 pixels as 0xAARRGGBB from the channels of their 16 even and 16 odd pixels,
//  in `pair_order()`. packus clamps to [0, 255].
PA_FORCE_INLINE void store32_even_odd(uint32_t* dst, const Channels& even, const Channels& odd){
    const __m256i alpha = _mm256_set1_epi8(-1);
    const __m256i b8 = _mm256_packus_epi16(even.b, odd.b);
    const __m256i g8 = _mm256_packus_epi16(even.g, odd.g);
    const __m256i r8 = _mm256_packus_epi16(even.r, odd.r);
    const __m256i bg_even = _mm256_unpacklo_epi8(b8, g8);
    const __m256i bg_odd  = _mm256_unpackhi_epi8(b8, g8);
    const __m256i ra_even = _mm256_unpacklo_epi8(r8, alpha);
    const __m256i ra_odd  = _mm256_unpackhi_epi8(r8, alpha);
    const __m256i even_0_15  = _mm256_unpacklo_epi16(bg_even, ra_even);     //  pairs 0, 1, 4, 5 | 2, 3, 6, 7
    const __m256i even_16_31 = _mm256_unpackhi_epi16(bg_even, ra_even);     //  pairs 8, 9, 12, 13 | 10, 11, 14, 15
    const __m256i odd_0_15   = _mm256_unpacklo_epi16(bg_odd, ra_odd);
    const __m256i odd_16_31  = _mm256_unpackhi_epi16(bg_odd, ra_odd);
    _mm256_storeu_si256((__m256i*)(dst + 0),  _mm256_unpacklo_epi32(even_0_15, odd_0_15));
    _mm256_storeu_si256((__m256i*)(dst + 8),  _mm256_unpackhi_epi32(even_0_15, odd_0_15));
    _mm256_storeu_si256((__m256i*)(dst + 16), _mm256_unpacklo_epi32(even_16_31, odd_16_31));
    _mm256_storeu_si256((__m256i*)(dst + 24), _mm256_unpackhi_epi32(even_16_31, odd_16_31));
}

struct Coefficients420{
    __m256i y_mult_even;  //  pmaddubsw on 2 luma bytes: Y_even * y_mult
    __m256i y_mult_odd;   //  pmaddubsw on 2 luma bytes: Y_odd * y_mult
    __m256i r_mult;     //  pmaddubsw on a chroma pair: Cr * cr_r
    __m256i g_mult;     //  pmaddubsw on a chroma pair: Cb * cb_g + Cr * cr_g
    __m256i cb_b;       //  pmullw on Cb
    __m256i r_bias;
    __m256i g_bias;
    __m256i b_bias;
    bool cr_first;      //  The chroma pairs are Cr Cb (NV21) in place of Cb Cr.

    Coefficients420(const YUVCoefficients& c, const YUVBiases& bias, bool p_cr_first)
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
        , cb_b  (_mm256_set1_epi16(c.cb_b))
        , r_bias(_mm256_set1_epi16(bias.r))
        , g_bias(_mm256_set1_epi16(bias.g))
        , b_bias(_mm256_set1_epi16(bias.b))
        , cr_first(p_cr_first)
    {}
};

//  Given 16 chroma pairs in `pair_order()`, return their chroma terms. cb_b doesn't
//  fit a signed byte, so B uses pmullw.
PA_FORCE_INLINE ChromaTerms compute_chroma_terms_420(__m256i chroma_pairs, const Coefficients420& c){
    const __m256i Cb = c.cr_first
        ? _mm256_srli_epi16(chroma_pairs, 8)
        : _mm256_and_si256(chroma_pairs, _mm256_set1_epi16(0x00ff));
    ChromaTerms ret;
    ret.r = _mm256_add_epi16(_mm256_maddubs_epi16(chroma_pairs, c.r_mult), c.r_bias);
    ret.g = _mm256_add_epi16(_mm256_maddubs_epi16(chroma_pairs, c.g_mult), c.g_bias);
    ret.b = _mm256_add_epi16(_mm256_mullo_epi16(Cb, c.cb_b), c.b_bias);
    return ret;
}

//  Write 32 pixels of one row, from its 32 luma bytes in `pair_order()`.
PA_FORCE_INLINE void convert32_420(uint32_t* dst, __m256i Y, const ChromaTerms& t, const Coefficients420& c){
    store32_even_odd(
        dst,
        compute_channels(_mm256_maddubs_epi16(Y, c.y_mult_even), t),
        compute_channels(_mm256_maddubs_epi16(Y, c.y_mult_odd), t)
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
    const Coefficients420 c(coefficients, yuv_biases(coefficients), nv21);
    const __m256i order = pair_order();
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
            const ChromaTerms t = compute_chroma_terms_420(load_in_pair_order(uv + x, order), c);
            convert32_420(d0 + x, load_in_pair_order(y0 + x, order), t, c);
            convert32_420(d1 + x, load_in_pair_order(y1 + x, order), t, c);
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



//  4:2:2 works in pixel order, since each 4 bytes hold 2 pixels and their chroma.
//
//  Write 32 pixels as 0xAARRGGBB from the channels of "first" and "second", whose
//  16-bit lanes hold these pixels:
//      first:  [0-3, 8-11   | 4-7, 12-15]
//      second: [16-19, 24-27 | 20-23, 28-31]
//  packus clamps to [0, 255]. With this order, no step needs to cross the 128-bit lanes.
PA_FORCE_INLINE void store32(uint32_t* dst, const Channels& first, const Channels& second){
    const __m256i alpha = _mm256_set1_epi8(-1);
    const __m256i b8 = _mm256_packus_epi16(first.b, second.b);
    const __m256i g8 = _mm256_packus_epi16(first.g, second.g);
    const __m256i r8 = _mm256_packus_epi16(first.r, second.r);
    const __m256i bg_first  = _mm256_unpacklo_epi8(b8, g8);
    const __m256i bg_second = _mm256_unpackhi_epi8(b8, g8);
    const __m256i ra_first  = _mm256_unpacklo_epi8(r8, alpha);
    const __m256i ra_second = _mm256_unpackhi_epi8(r8, alpha);
    _mm256_storeu_si256((__m256i*)(dst + 0),  _mm256_unpacklo_epi16(bg_first, ra_first));
    _mm256_storeu_si256((__m256i*)(dst + 8),  _mm256_unpackhi_epi16(bg_first, ra_first));
    _mm256_storeu_si256((__m256i*)(dst + 16), _mm256_unpacklo_epi16(bg_second, ra_second));
    _mm256_storeu_si256((__m256i*)(dst + 24), _mm256_unpackhi_epi16(bg_second, ra_second));
}

struct Coefficients422{
    __m256i y_mult;     //  pmaddubsw on the bytes: Y * y_mult for each pixel
    __m256i g_mult;     //  pmaddubsw on the bytes: the words [Cb * cb_g, Cr * cr_g] of each pair
    __m256i b_r_mult;   //  pmullw on the words [Cb, Cr]: [Cb * cb_b, Cr * cr_r]
    __m256i b_r_bias;   //  [b_bias, r_bias]
    __m256i g_bias;
    __m256i ones;
    __m256i copy_low;   //  pshufb: copy the low word of each pair to both words
    __m256i copy_high;  //  pshufb: copy the high word of each pair to both words

    Coefficients422(const YUVCoefficients& c, const YUVBiases& bias, bool uyvy)
        : y_mult(uyvy
            ? repeat_bytes(0, c.y_mult, 0, c.y_mult)
            : repeat_bytes(c.y_mult, 0, c.y_mult, 0)
        )
        , g_mult(uyvy
            ? repeat_bytes(c.cb_g, 0, c.cr_g, 0)
            : repeat_bytes(0, c.cb_g, 0, c.cr_g)
        )
        , b_r_mult(repeat_words(c.cb_b, c.cr_r))
        , b_r_bias(repeat_words(bias.b, bias.r))
        , g_bias (_mm256_set1_epi16(bias.g))
        , ones   (_mm256_set1_epi16(1))
        , copy_low (_mm256_broadcastsi128_si256(_mm_setr_epi8(0, 1, 0, 1, 4, 5, 4, 5, 8, 9, 8, 9, 12, 13, 12, 13)))
        , copy_high(_mm256_broadcastsi128_si256(_mm_setr_epi8(2, 3, 2, 3, 6, 7, 6, 7, 10, 11, 10, 11, 14, 15, 14, 15)))
    {}
};

//  Return the channels of the 16 pixels in 8 packed pairs: Y0 Cb Y1 Cr (YUY2) or
//  Cb Y0 Cr Y1 (UYVY). The 2 pixels of each pair are in the 2 words of its 4 bytes.
template <bool uyvy>
PA_FORCE_INLINE Channels convert16_422(__m256i pairs, const Coefficients422& c){
    //  The words [Cb, Cr] of each pair.
    const __m256i chroma = uyvy
        ? _mm256_and_si256(pairs, _mm256_set1_epi16(0x00ff))
        : _mm256_srli_epi16(pairs, 8);
    const __m256i b_r_terms = _mm256_add_epi16(_mm256_mullo_epi16(chroma, c.b_r_mult), c.b_r_bias);
    //  pmaddwd adds the 2 words into the low word, and leaves 0 in the high word.
    const __m256i g_sums = _mm256_madd_epi16(_mm256_maddubs_epi16(pairs, c.g_mult), c.ones);
    ChromaTerms t;
    t.r = _mm256_shuffle_epi8(b_r_terms, c.copy_high);
    t.b = _mm256_shuffle_epi8(b_r_terms, c.copy_low);
    t.g = _mm256_add_epi16(_mm256_shuffle_epi8(g_sums, c.copy_low), c.g_bias);
    return compute_channels(_mm256_maddubs_epi16(pairs, c.y_mult), t);
}

//  Load 16 pixels of packed 4:2:2 with the 8-byte units in the order [0, 2, 1, 3],
//  which `store32()` needs.
PA_FORCE_INLINE __m256i load_for_store32(const uint8_t* ptr){
    return _mm256_permute4x64_epi64(_mm256_loadu_si256((const __m256i*)ptr), _MM_SHUFFLE(3, 1, 2, 0));
}

template <bool uyvy>
void convert_packed422(
    size_t width, size_t height,
    const uint8_t* src, size_t src_bytes_per_row,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    const Coefficients422 c(coefficients, yuv_biases(coefficients), uyvy);
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    //  Byte offsets in each 4-byte pair.
    constexpr int y0_off = uyvy ? 1 : 0;
    constexpr int cb_off = uyvy ? 0 : 1;
    constexpr int y1_off = uyvy ? 3 : 2;
    constexpr int cr_off = uyvy ? 2 : 3;

    for (size_t r = 0; r < height; r++){
        const uint8_t* s = src + r * src_bytes_per_row;
        uint32_t* d = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            const uint8_t* pairs = s + x * PACKED_BYTES_PER_PIXEL;
            store32(
                d + x,
                convert16_422<uyvy>(load_for_store32(pairs), c),
                convert16_422<uyvy>(load_for_store32(pairs + sizeof(__m256i)), c)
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


}



void convert_YUY2_to_RGB32_x64_AVX2(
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
void convert_UYVY_to_RGB32_x64_AVX2(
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

void convert_YUV420P_to_RGB32_x64_AVX2(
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
    const Coefficients420 c(coefficients, yuv_biases(coefficients), false);
    const __m256i order = pair_order();
    const size_t vector_width = width - width % PIXELS_PER_ITERATION;

    for (size_t r = 0; r + 1 < height; r += 2){
        const uint8_t* y0 = plane_Y + r * Y_bytes_per_row;
        const uint8_t* y1 = y0 + Y_bytes_per_row;
        const uint8_t* u = plane_U + (r >> 1) * U_bytes_per_row;
        const uint8_t* v = plane_V + (r >> 1) * V_bytes_per_row;
        uint32_t* d0 = (uint32_t*)((uint8_t*)dst + r * dst_bytes_per_row);
        uint32_t* d1 = (uint32_t*)((uint8_t*)d0 + dst_bytes_per_row);

        for (size_t x = 0; x < vector_width; x += PIXELS_PER_ITERATION){
            //  Interleave 16 Cb and 16 Cr into the Cb Cr pairs of NV12.
            const __m128i U = _mm_loadu_si128((const __m128i*)(u + (x >> 1)));
            const __m128i V = _mm_loadu_si128((const __m128i*)(v + (x >> 1)));
            const __m256i pairs = _mm256_permutevar8x32_epi32(
                _mm256_set_m128i(_mm_unpackhi_epi8(U, V), _mm_unpacklo_epi8(U, V)), order
            );
            const ChromaTerms t = compute_chroma_terms_420(pairs, c);
            convert32_420(d0 + x, load_in_pair_order(y0 + x, order), t, c);
            convert32_420(d1 + x, load_in_pair_order(y1 + x, order), t, c);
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

void convert_NV12_to_RGB32_x64_AVX2(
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
