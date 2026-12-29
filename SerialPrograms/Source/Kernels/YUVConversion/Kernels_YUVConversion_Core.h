/*  YUV Conversion (scalar core)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The SIMD paths use this for row tails and must match it exactly.
 *  It also has the math the SIMD paths share, and declares every
 *  implementation of the kernels, for the dispatchers
 *  in Kernels_YUVConversion.cpp and for Kernels_YUVConversion_Tests.cpp.
 *
 */

#ifndef PokemonAutomation_Kernels_YUVConversion_Core_H
#define PokemonAutomation_Kernels_YUVConversion_Core_H

#include <algorithm>
#include "Kernels_YUVConversion.h"

namespace PokemonAutomation{
namespace Kernels{


//  Saturating, to match the SIMD paths.
inline int32_t yuv_adds16(int32_t a, int32_t b){
    return std::min(std::max(a + b, -32768), 32767);
}
inline uint8_t yuv_clamp_shift(int32_t value){
    return (uint8_t)std::min(std::max(yuv_adds16(value, 32) >> 6, 0), 255);
}

inline uint32_t yuv_to_rgb32(
    int32_t Y, int32_t Cb, int32_t Cr, const YUVCoefficients& c
){
    const int32_t luma = (Y - c.y_offset) * c.y_mult;
    const int32_t cb = Cb - 128;
    const int32_t cr = Cr - 128;

    const int32_t r = yuv_adds16(luma, cr * c.cr_r);
    const int32_t g = yuv_adds16(yuv_adds16(luma, -(cb * c.cb_g)), -(cr * c.cr_g));
    const int32_t b = yuv_adds16(luma, cb * c.cb_b);

    return 0xff000000
         | ((uint32_t)yuv_clamp_shift(r) << 16)
         | ((uint32_t)yuv_clamp_shift(g) << 8)
         |  (uint32_t)yuv_clamp_shift(b);
}



//  The SIMD kernels multiply the raw bytes by the coefficients and fold the constant
//  parts of `yuv_to_rgb32()` (-128 on chroma, -y_offset on luma, +32 to round) into
//  one bias per channel:
//      R = (Y*y_mult + (Cr*cr_r           + bias.r)) >> 6
//      G = (Y*y_mult - (Cb*cb_g + Cr*cr_g + bias.g)) >> 6
//      B = (Y*y_mult + (Cb*cb_b           + bias.b)) >> 6     (the add saturates)
//  then clamp to [0, 255]. The chroma terms are computed once per chroma pair, and
//  once for both rows in 4:2:0, so most of the per-pixel work is one add per channel.
struct YUVBiases{
    int16_t r;
    int16_t g;
    int16_t b;
};
inline YUVBiases yuv_biases(const YUVCoefficients& c){
    const int32_t luma_offset = c.y_offset * c.y_mult;
    YUVBiases ret;
    ret.r = (int16_t)(32 - 128 * c.cr_r - luma_offset);
    ret.g = (int16_t)(luma_offset - 32 - 128 * (c.cb_g + c.cr_g));
    ret.b = (int16_t)(32 - 128 * c.cb_b - luma_offset);
    return ret;
}

//  Return whether the math of `yuv_biases()` gives exactly what `yuv_to_rgb32()` gives
//  for these coefficients. It needs:
//   1. y_mult, cr_r, cb_g and cr_g in [0, 127]: x64 multiplies them as signed bytes
//      with pmaddubsw. cb_b and y_offset in [0, 255].
//   2. No sum to leave int16, so that 16-bit lanes hold every value exactly, except B,
//      whose add saturates like the scalar code. With exact values, the saturating
//      steps of `yuv_to_rgb32()` change nothing.
//  The coefficients from `yuv_coefficients()` pass. For others, the kernels call the
//  Default implementation.
inline bool yuv_kernels_are_exact(const YUVCoefficients& c){
    if (c.y_offset < 0 || c.y_offset > 255 || c.cb_b < 0 || c.cb_b > 255){
        return false;
    }
    for (int32_t coefficient : {(int32_t)c.y_mult, (int32_t)c.cr_r, (int32_t)c.cb_g, (int32_t)c.cr_g}){
        if (coefficient < 0 || coefficient > 127){
            return false;
        }
    }
    auto fits_int16 = [](int32_t low, int32_t high){
        return low >= -32768 && high <= 32767;
    };
    const YUVBiases bias = yuv_biases(c);
    const int32_t max_luma = 255 * c.y_mult;
    const int32_t max_green_chroma = 255 * (c.cb_g + c.cr_g);
    const int32_t luma_offset = c.y_offset * c.y_mult;
    return fits_int16(bias.r, max_luma + 255 * c.cr_r + bias.r)                 //  R
        && fits_int16(0, max_green_chroma)                                      //  Cb*cb_g + Cr*cr_g
        && fits_int16(bias.g, max_green_chroma + bias.g)                        //  G chroma term
        && fits_int16(-(max_green_chroma + bias.g), max_luma - bias.g)          //  G
        && fits_int16(bias.b, 255 * c.cb_b + bias.b)                            //  B chroma term
        //  `yuv_to_rgb32()` saturates G after subtracting the Cb term.
        && fits_int16(-luma_offset - 127 * c.cb_g, max_luma - luma_offset + 128 * c.cb_g);
}



//  The implementations for each instruction set, defined in Kernels_YUVConversion_<suffix>.cpp.
//  Each has the same parameters as the dispatcher of the same name in Kernels_YUVConversion.h.
#define PA_DECLARE_YUV_KERNELS(suffix) \
    void convert_YUY2_to_RGB32_##suffix( \
        size_t width, size_t height, \
        const uint8_t* src, size_t src_bytes_per_row, \
        uint32_t* dst, size_t dst_bytes_per_row, \
        const YUVCoefficients& coefficients \
    ); \
    void convert_UYVY_to_RGB32_##suffix( \
        size_t width, size_t height, \
        const uint8_t* src, size_t src_bytes_per_row, \
        uint32_t* dst, size_t dst_bytes_per_row, \
        const YUVCoefficients& coefficients \
    ); \
    void convert_YUV420P_to_RGB32_##suffix( \
        size_t width, size_t height, \
        const uint8_t* plane_Y, size_t Y_bytes_per_row, \
        const uint8_t* plane_U, size_t U_bytes_per_row, \
        const uint8_t* plane_V, size_t V_bytes_per_row, \
        uint32_t* dst, size_t dst_bytes_per_row, \
        const YUVCoefficients& coefficients \
    ); \
    void convert_NV12_to_RGB32_##suffix( \
        size_t width, size_t height, \
        const uint8_t* plane_Y, size_t Y_bytes_per_row, \
        const uint8_t* plane_UV, size_t UV_bytes_per_row, \
        bool swap_chroma, \
        uint32_t* dst, size_t dst_bytes_per_row, \
        const YUVCoefficients& coefficients \
    );

PA_DECLARE_YUV_KERNELS(Default)
PA_DECLARE_YUV_KERNELS(x64_SSE41)
PA_DECLARE_YUV_KERNELS(x64_AVX2)
PA_DECLARE_YUV_KERNELS(x64_AVX512VBMI)
PA_DECLARE_YUV_KERNELS(arm64_NEON)

#undef PA_DECLARE_YUV_KERNELS



}
}
#endif
