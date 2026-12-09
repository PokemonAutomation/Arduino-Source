/*  Video Frame RHI Uniforms Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include "CommonFramework/VideoPipeline/YUVFrameConversion.h"
#include "VideoFrameRhiUniforms.h"
#include "VideoFrameRhiUniforms_Tests.h"

namespace PokemonAutomation{
namespace{


//  The fragment shader's conversion in Shaders/VideoFrame.frag, with the
//  uniforms the widget uploads. Returns R, G, B in [0, 255].
void yuv_to_rgb(float out[3], const VideoShaderYUV& yuv, int Y, int Cb, int Cr){
    const float y = Y / 255.f;
    const float cb = Cb / 255.f - 128.f / 255.f;
    const float cr = Cr / 255.f - 128.f / 255.f;
    const float l = (y - yuv.luma[0]) * yuv.luma[1];
    const float rgb[3] = {
        l + cr * yuv.chroma[0],
        l - cb * yuv.chroma[1] - cr * yuv.chroma[2],
        l + cb * yuv.chroma[3],
    };
    for (int c = 0; c < 3; c++){
        out[c] = std::clamp(rgb[c], 0.f, 1.f) * 255.f;
    }
}

//  The CPU kernels round to an integer, so the float result may be up to half a
//  step away.
const float TOLERANCE = 0.5f + 1e-3f;

const int GRID[] = {0, 16, 40, 64, 100, 128, 160, 192, 235, 240, 255};

struct Case{
    const char* name;
    YUVFrameColorSpace color_space;
    size_t frame_height;    //  Picks BT.601 or BT.709 when the color space is unspecified.
    Kernels::YUVColorRange range;
    bool force_full_range;
};
const Case CASES[] = {
    {"BT.601 limited", YUVFrameColorSpace::BT601, 2, Kernels::YUVColorRange::Limited, false},
    {"BT.601 full", YUVFrameColorSpace::BT601, 2, Kernels::YUVColorRange::Full, false},
    {"BT.709 limited", YUVFrameColorSpace::BT709, 2, Kernels::YUVColorRange::Limited, false},
    {"BT.709 full", YUVFrameColorSpace::BT709, 2, Kernels::YUVColorRange::Full, false},
    {"BT.601 limited forced full", YUVFrameColorSpace::BT601, 2, Kernels::YUVColorRange::Limited, true},
    {"BT.709 limited forced full", YUVFrameColorSpace::BT709, 2, Kernels::YUVColorRange::Limited, true},
    {"unspecified SD", YUVFrameColorSpace::Unspecified, 576, Kernels::YUVColorRange::Limited, false},
    {"unspecified HD", YUVFrameColorSpace::Unspecified, 1080, Kernels::YUVColorRange::Limited, false},
};

UnitTestResult test_matches_CPU(){
    for (const Case& test : CASES){
        //  A YUYV frame: 2 pixels wide, with "frame_height" rows that all repeat the same bytes.
        const size_t height = test.frame_height;
        for (int Y : GRID){
            for (int Cb : GRID){
                for (int Cr : GRID){
                    const uint8_t pair[4] = {(uint8_t)Y, (uint8_t)Cb, (uint8_t)Y, (uint8_t)Cr};
                    YUVFrameView view;
                    view.pixel_format = FramePixelFormat::YUYV;
                    view.width = 2;
                    view.height = height;
                    view.planes[0].data = pair;
                    view.planes[0].bytes_per_row = 0;
                    view.color_space = test.color_space;
                    view.color_range = test.range;

                    const ImageRGB32 cpu = convert_YUV_frame_to_ImageRGB32(view, test.force_full_range);
                    if (!cpu){
                        return std::string("The CPU conversion failed.");
                    }
                    const VideoShaderYUV yuv = to_shader_YUV(yuv_frame_coefficients(view, test.force_full_range));
                    float gpu[3];
                    yuv_to_rgb(gpu, yuv, Y, Cb, Cr);

                    const uint32_t pixel = cpu.pixel(0, 0);
                    const int expected[3] = {(int)((pixel >> 16) & 0xff), (int)((pixel >> 8) & 0xff), (int)(pixel & 0xff)};
                    for (int c = 0; c < 3; c++){
                        if (std::abs(gpu[c] - expected[c]) > TOLERANCE){
                            return std::format(
                                "{}: Y={} Cb={} Cr={}: channel {} is {:.2f} on the GPU, {} on the CPU.",
                                test.name, Y, Cb, Cr, "RGB"[c], gpu[c], expected[c]
                            );
                        }
                    }
                }
            }
        }
    }
    return true;
}

//  The fragment shader's "fetch()" for the pixel (x, y), on small byte buffers
//  that stand in for the textures the widget uploads. Keep in sync with
//  Shaders/VideoFrame.frag.
//      Packed: one RGBA8 texel (r, g, b, a) holds 2 pixels.
//      NV12/NV21: R8 luma texture, RG8 chroma texture at half size.
void shader_fetch(
    float out[3], const VideoShaderYUV& yuv,
    FramePixelFormat pixel_format, const uint8_t* luma, const uint8_t* chroma,
    size_t width, size_t x, size_t y
){
    int Y, Cb, Cr;
    const bool odd = (x % 2) != 0;
    switch (pixel_format){
    case FramePixelFormat::YUYV:{
        const uint8_t* t = luma + y * width * 2 + (x / 2) * 4;
        Y = odd ? t[2] : t[0];      //  b : r
        Cb = t[1];                  //  g
        Cr = t[3];                  //  a
        break;
    }
    case FramePixelFormat::UYVY:{
        const uint8_t* t = luma + y * width * 2 + (x / 2) * 4;
        Y = odd ? t[3] : t[1];      //  a : g
        Cb = t[0];                  //  r
        Cr = t[2];                  //  b
        break;
    }
    default:{
        Y = luma[y * width + x];
        const uint8_t* c = chroma + (y / 2) * width + (x / 2) * 2;
        //  NV21 swaps the two channels, like ".gr" in the shader.
        Cb = pixel_format == FramePixelFormat::NV12 ? c[0] : c[1];
        Cr = pixel_format == FramePixelFormat::NV12 ? c[1] : c[0];
    }
    }
    yuv_to_rgb(out, yuv, Y, Cb, Cr);
}

UnitTestResult test_formats_match_CPU(){
    //  4x2 frames of deterministic pseudo-random bytes, so the two pixels of a
    //  pair and the rows all differ.
    const size_t width = 4;
    const size_t height = 2;
    const FramePixelFormat FORMATS[] = {
        FramePixelFormat::YUYV, FramePixelFormat::UYVY, FramePixelFormat::NV12, FramePixelFormat::NV21,
    };
    const char* NAMES[] = {"YUYV", "UYVY", "NV12", "NV21"};
    const YUVFrameColorSpace SPACES[] = {YUVFrameColorSpace::BT601, YUVFrameColorSpace::BT709};

    uint32_t seed = 12345;
    for (int l = 0; l < 4; l++){
        for (YUVFrameColorSpace space : SPACES){
            for (int round = 0; round < 8; round++){
                uint8_t luma[16];
                uint8_t chroma[4];
                for (uint8_t& byte : luma){
                    seed = seed * 1664525u + 1013904223u;
                    byte = (uint8_t)(seed >> 24);
                }
                for (uint8_t& byte : chroma){
                    seed = seed * 1664525u + 1013904223u;
                    byte = (uint8_t)(seed >> 24);
                }
                const bool packed = l < 2;

                YUVFrameView view;
                view.pixel_format = FORMATS[l];
                view.width = width;
                view.height = height;
                view.planes[0].data = luma;
                view.planes[0].bytes_per_row = packed ? width * 2 : width;
                view.planes[1].data = chroma;
                view.planes[1].bytes_per_row = width;
                view.color_space = space;
                view.color_range = Kernels::YUVColorRange::Limited;

                const ImageRGB32 cpu = convert_YUV_frame_to_ImageRGB32(view, false);
                if (!cpu){
                    return std::string("The CPU conversion failed.");
                }
                const VideoShaderYUV yuv = to_shader_YUV(yuv_frame_coefficients(view, false));
                for (size_t y = 0; y < height; y++){
                    for (size_t x = 0; x < width; x++){
                        float gpu[3];
                        shader_fetch(gpu, yuv, FORMATS[l], luma, chroma, width, x, y);
                        const uint32_t pixel = cpu.pixel(x, y);
                        const int expected[3] = {(int)((pixel >> 16) & 0xff), (int)((pixel >> 8) & 0xff), (int)(pixel & 0xff)};
                        for (int c = 0; c < 3; c++){
                            if (std::abs(gpu[c] - expected[c]) > TOLERANCE){
                                return std::format(
                                    "{}: round {}: pixel ({}, {}): channel {} is {:.2f} on the GPU, {} on the CPU.",
                                    NAMES[l], round, x, y, "RGB"[c], gpu[c], expected[c]
                                );
                            }
                        }
                    }
                }
            }
        }
    }
    return true;
}


class Test_VideoFrameRhiUniforms : public UnitTest{
public:
    using Function = UnitTestResult (*)();

    Test_VideoFrameRhiUniforms(const char* name, Function function)
        : UnitTest(std::string("VideoPipeline::VideoFrameRhiUniforms - ") + name)
        , m_function(function)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        return m_function();
    }

private:
    Function m_function;
};


}


void add_tests_VideoFrameRhiUniforms(UnitTestDatabase& database){
    database.add<Test_VideoFrameRhiUniforms>("matches the CPU kernels", &test_matches_CPU);
    database.add<Test_VideoFrameRhiUniforms>("pixel formats match the CPU kernels", &test_formats_match_CPU);
}



}
