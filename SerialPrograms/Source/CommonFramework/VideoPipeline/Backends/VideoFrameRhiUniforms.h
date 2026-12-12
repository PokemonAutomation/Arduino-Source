/*  Video Frame RHI Uniforms
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      The YUV to RGB constants the GPU renderer's fragment shader uses.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoFrameRhiUniforms_H
#define PokemonAutomation_VideoPipeline_VideoFrameRhiUniforms_H

#include "Kernels/YUVConversion/Kernels_YUVConversion.h"

namespace PokemonAutomation{


//  The kernels' coefficients with the 8-bit Q6 units scaled to the shader's [0, 1]
//  units. "yuv_to_rgb()" in Shaders/VideoFrame.frag applies them.
struct VideoShaderYUV{
    float luma[2];      //  y_offset, y_mult
    float chroma[4];    //  cr_r, cb_g, cr_g, cb_b
};

VideoShaderYUV to_shader_YUV(const Kernels::YUVCoefficients& coefficients);



}
#endif
