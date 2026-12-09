/*  Video Frame RHI Uniforms
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "VideoFrameRhiUniforms.h"

namespace PokemonAutomation{


VideoShaderYUV to_shader_YUV(const Kernels::YUVCoefficients& coefficients){
    VideoShaderYUV ret;
    ret.luma[0] = coefficients.y_offset / 255.f;
    ret.luma[1] = coefficients.y_mult / 64.f;
    ret.chroma[0] = coefficients.cr_r / 64.f;
    ret.chroma[1] = coefficients.cb_g / 64.f;
    ret.chroma[2] = coefficients.cr_g / 64.f;
    ret.chroma[3] = coefficients.cb_b / 64.f;
    return ret;
}



}
