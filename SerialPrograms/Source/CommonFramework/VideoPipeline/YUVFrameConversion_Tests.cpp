/*  YUV Frame Conversion Tests
 *
 */

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <string>
#include <vector>
#include "YUVFrameConversion.h"
#include "YUVFrameConversion_Tests.h"

namespace PokemonAutomation{
namespace{

using namespace Kernels;

//  The test color is rounded to 8-bit Y, Cb and Cr, and the kernels round their
//  coefficients. The largest error seen for this color is 1. GOLDEN_TOLERANCE in
//  Kernels_YUVConversion_Tests.cpp is 3 because it covers many more colors.
constexpr int TOLERANCE = 2;

//  Padding after each row, to check that the converter uses the stride, not the width.
constexpr size_t ROW_PADDING = 13;

//  Far from gray, with a different Cb and Cr, so that a chroma swap or the wrong
//  color space shows.
constexpr int TEST_RGB[3] = {200, 60, 120};

const FramePixelFormat ALL_FORMATS[] = {
    FramePixelFormat::YUYV, FramePixelFormat::UYVY, FramePixelFormat::YUV420P,
    FramePixelFormat::YV12, FramePixelFormat::NV12, FramePixelFormat::NV21,
};
const char* const FORMAT_NAMES[] = {"YUYV", "UYVY", "YUV420P", "YV12", "NV12", "NV21"};
bool is_4_2_0(FramePixelFormat pixel_format){
    return pixel_format != FramePixelFormat::YUYV && pixel_format != FramePixelFormat::UYVY;
}


//  The standard's RGB to YCbCr equations, rounded to bytes.
void rgb_to_YCbCr(int out[3], YUVColorSpace space, YUVColorRange range){
    const double Kr = space == YUVColorSpace::BT709 ? 0.2126 : 0.299;
    const double Kb = space == YUVColorSpace::BT709 ? 0.0722 : 0.114;
    const double y = Kr * TEST_RGB[0] / 255 + (1 - Kr - Kb) * TEST_RGB[1] / 255 + Kb * TEST_RGB[2] / 255;
    const double cb = (TEST_RGB[2] / 255. - y) / (2 * (1 - Kb));
    const double cr = (TEST_RGB[0] / 255. - y) / (2 * (1 - Kr));
    const bool full = range == YUVColorRange::Full;
    out[0] = (int)std::lround(full ? 255 * y : 16 + 219 * y);
    out[1] = (int)std::lround(128 + (full ? 255 : 224) * cb);
    out[2] = (int)std::lround(128 + (full ? 255 : 224) * cr);
}


//  A frame of one color, with its own memory.
struct TestFrame{
    std::vector<uint8_t> planes[3];
    YUVFrameView view;

    TestFrame(
        FramePixelFormat pixel_format, size_t width, size_t height, const int ycc[3],
        YUVFrameColorSpace space, YUVColorRange range
    ){
        view.pixel_format = pixel_format;
        view.width = width;
        view.height = height;
        view.color_space = space;
        view.color_range = range;

        const size_t cw = (width + 1) / 2;
        const size_t ch = (height + 1) / 2;
        const uint8_t Y = (uint8_t)ycc[0], Cb = (uint8_t)ycc[1], Cr = (uint8_t)ycc[2];
        switch (pixel_format){
        case FramePixelFormat::YUYV:
            make_plane(0, width * 2, height, {Y, Cb, Y, Cr});
            break;
        case FramePixelFormat::UYVY:
            make_plane(0, width * 2, height, {Cb, Y, Cr, Y});
            break;
        case FramePixelFormat::YUV420P:
        case FramePixelFormat::YV12:
            make_plane(0, width, height, {Y});
            make_plane(1, cw, ch, {pixel_format == FramePixelFormat::YV12 ? Cr : Cb});
            make_plane(2, cw, ch, {pixel_format == FramePixelFormat::YV12 ? Cb : Cr});
            break;
        case FramePixelFormat::NV12:
        case FramePixelFormat::NV21:
            make_plane(0, width, height, {Y});
            make_plane(1, cw * 2, ch, pixel_format == FramePixelFormat::NV21 ? std::vector<uint8_t>{Cr, Cb} : std::vector<uint8_t>{Cb, Cr});
            break;
        }
    }

private:
    void make_plane(size_t index, size_t row_bytes, size_t rows, const std::vector<uint8_t>& pattern){
        const size_t stride = row_bytes + ROW_PADDING;
        planes[index].assign(stride * rows, 0xff);
        for (size_t row = 0; row < rows; row++){
            for (size_t c = 0; c < row_bytes; c++){
                planes[index][row * stride + c] = pattern[c % pattern.size()];
            }
        }
        view.planes[index] = {planes[index].data(), stride};
    }
};


//  Return an error if the image isn't width x height pixels of the test color.
std::string check_image(const ImageRGB32& image, size_t width, size_t height){
    if (!image || image.width() != width || image.height() != height){
        return "Wrong size or empty image.";
    }
    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            const uint32_t pixel = image.pixel(x, y);
            const int got[3] = {(int)((pixel >> 16) & 0xff), (int)((pixel >> 8) & 0xff), (int)(pixel & 0xff)};
            for (int c = 0; c < 3; c++){
                if (std::abs(got[c] - TEST_RGB[c]) > TOLERANCE){
                    return std::format("Pixel ({}, {}) is ({}, {}, {}).", x, y, got[0], got[1], got[2]);
                }
            }
        }
    }
    return "";
}

//  Convert a frame whose bytes are the test color in "bytes_space" and "bytes_range".
std::string check_color(
    FramePixelFormat pixel_format, size_t width, size_t height,
    YUVColorSpace bytes_space, YUVColorRange bytes_range,
    YUVFrameColorSpace declared_space, YUVColorRange declared_range, bool force_full_range
){
    int ycc[3];
    rgb_to_YCbCr(ycc, bytes_space, bytes_range);
    TestFrame frame(pixel_format, width, height, ycc, declared_space, declared_range);
    return check_image(convert_YUV_frame_to_ImageRGB32(frame.view, force_full_range), width, height);
}


class Test_YUVFrameConversion : public UnitTest{
public:
    enum class Case{ PixelFormats, Range, UndeclaredColorSpace, OddSizes };

    Test_YUVFrameConversion(const char* name, Case test_case)
        : UnitTest(std::string("VideoPipeline::YUVFrameConversion - ") + name)
        , m_case(test_case)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr YUVColorSpace S601 = YUVColorSpace::BT601;
        constexpr YUVColorSpace S709 = YUVColorSpace::BT709;
        constexpr YUVColorRange LIMITED = YUVColorRange::Limited;
        constexpr YUVColorRange FULL = YUVColorRange::Full;
        auto declared = [](YUVColorSpace space){
            return space == S709 ? YUVFrameColorSpace::BT709 : YUVFrameColorSpace::BT601;
        };

        for (FramePixelFormat pixel_format : ALL_FORMATS){
            const std::string name = FORMAT_NAMES[(int)pixel_format];
            std::string error;
            switch (m_case){
            case Case::PixelFormats:
                //  Plane order, the YV12 and NV21 chroma swaps, and padded rows.
                error = check_color(pixel_format, 70, 6, S601, LIMITED, YUVFrameColorSpace::BT601, LIMITED, false);
                break;
            case Case::Range:
                for (YUVColorSpace space : {S601, S709}){
                    //  Declared range, then a frame that says limited but holds full range.
                    error += check_color(pixel_format, 18, 4, space, LIMITED, declared(space), LIMITED, false);
                    error += check_color(pixel_format, 18, 4, space, FULL, declared(space), FULL, false);
                    error += check_color(pixel_format, 18, 4, space, FULL, declared(space), LIMITED, true);
                    error += check_color(pixel_format, 18, 4, space, FULL, declared(space), FULL, true);
                }
                break;
            case Case::UndeclaredColorSpace:
                //  BT.601 up to 576 rows, BT.709 above.
                for (size_t height : {576, 578}){
                    error += check_color(
                        pixel_format, 4, height, height > 576 ? S709 : S601, LIMITED,
                        YUVFrameColorSpace::Unspecified, LIMITED, false
                    );
                }
                break;
            case Case::OddSizes:
                //  An odd width, and an odd height in 4:2:0, are rejected.
                //  An odd height in 4:2:2 converts.
                for (const auto& size : {std::pair<size_t, size_t>{17, 4}, {17, 5}, {18, 5}}){
                    const bool converts = size.first % 2 == 0 && (size.second % 2 == 0 || !is_4_2_0(pixel_format));
                    const std::string result = check_color(
                        pixel_format, size.first, size.second, S601, LIMITED, YUVFrameColorSpace::BT601, LIMITED, false
                    );
                    if (converts != result.empty()){
                        error += std::format("{}x{}: {} ", size.first, size.second, result);
                    }
                }
                break;
            }
            if (!error.empty()){
                return name + ": " + error;
            }
        }
        return true;
    }

private:
    Case m_case;
};


}


void add_tests_YUVFrameConversion(UnitTestDatabase& database){
    using Case = Test_YUVFrameConversion::Case;
    database.add<Test_YUVFrameConversion>("PixelFormats", Case::PixelFormats);
    database.add<Test_YUVFrameConversion>("Range", Case::Range);
    database.add<Test_YUVFrameConversion>("Undeclared color space", Case::UndeclaredColorSpace);
    database.add<Test_YUVFrameConversion>("Odd sizes", Case::OddSizes);
}



}
