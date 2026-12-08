/*  YUV Conversion (scalar core)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The SIMD paths use this for row tails and must match it exactly.
 *  It also declares every implementation of the kernels, for the dispatchers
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
PA_DECLARE_YUV_KERNELS(arm64_NEON)

#undef PA_DECLARE_YUV_KERNELS



}
}
#endif
