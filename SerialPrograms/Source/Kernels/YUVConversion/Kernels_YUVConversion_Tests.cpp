/*  YUV Conversion Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Each test checks one implementation of the YUV to RGB kernels on one YUV layout,
 *  in two ways:
 *  1. Golden colors: convert frames of known colors, like the color bars of a video
 *     test signal, and check that each pixel comes out as the RGB color it stands for.
 *     This checks the math: the color matrix, the range and the order of Cb and Cr.
 *  2. Random frames: convert frames of random bytes, and check that each pixel is
 *     exactly `yuv_to_rgb32()` of its own Y, Cb and Cr. This checks that each pixel
 *     reads the right bytes, and that the SIMD math rounds and saturates like the
 *     scalar math for every byte value.
 *
 */

#include <algorithm>
#include <cstdlib>
#include <format>
#include <random>
#include <string>
#include <vector>
#include "Common/Cpp/CpuId/CpuId.h"
#include "Common/Cpp/Containers/GuardPageBuffer.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels_YUVConversion_Core.h"
#include "Kernels_YUVConversion_Tests.h"

namespace PokemonAutomation{
namespace Kernels{
namespace{



//  One implementation of the YUV kernels: its name in the test names, and its function
//  for each layout. The tests call these functions directly, so that each implementation
//  this CPU supports is tested.
struct YUVConversionImplementation{
    std::string name;
    decltype(&convert_YUY2_to_RGB32) convert_YUY2;
    decltype(&convert_UYVY_to_RGB32) convert_UYVY;
    decltype(&convert_YUV420P_to_RGB32) convert_YUV420P;
    decltype(&convert_NV12_to_RGB32) convert_NV12;
};

//  The YUV layouts the kernels read.
enum class YUVLayout{
    YUY2,       //  Packed 4:2:2: Y0 Cb Y1 Cr
    UYVY,       //  Packed 4:2:2: Cb Y0 Cr Y1
    YUV420P,    //  Planar 4:2:0: a Y plane, a Cb plane and a Cr plane
    NV12,       //  Semi-planar 4:2:0: a Y plane and a plane of Cb Cr pairs
    NV21,       //  Semi-planar 4:2:0: a Y plane and a plane of Cr Cb pairs
};
const YUVLayout ALL_YUV_LAYOUTS[] = {
    YUVLayout::YUY2,
    YUVLayout::UYVY,
    YUVLayout::YUV420P,
    YUVLayout::NV12,
    YUVLayout::NV21,
};

std::string get_layout_name(YUVLayout layout){
    switch (layout){
    case YUVLayout::YUY2:       return "YUY2";
    case YUVLayout::UYVY:       return "UYVY";
    case YUVLayout::YUV420P:    return "YUV420P";
    case YUVLayout::NV12:       return "NV12";
    case YUVLayout::NV21:       return "NV21";
    }
    return "Unknown";
}



//  Pixels per Cb and Cr sample along each shared axis: 4:2:2 shares one Cb and Cr
//  between 2 pixels of a row, and 4:2:0 between a 2x2 block of pixels.
constexpr size_t CHROMA_SUBSAMPLING = 2;

//  Bytes per pair of pixels in packed 4:2:2: 2 Y, 1 Cb and 1 Cr.
constexpr size_t PACKED_PAIR_BYTES = 4;

//  Bytes per Cb Cr pair in the chroma plane of NV12 and NV21.
constexpr size_t CHROMA_PAIR_BYTES = 2;

//  Bytes of padding after each row of a YUV plane, except the last. The kernels must
//  step from row to row by bytes per row. An odd number also puts rows at unaligned
//  addresses.
constexpr size_t INPUT_ROW_PADDING_BYTES = 5;

//  Pixels of padding after each row of the RGB output, except the last.
constexpr size_t OUTPUT_ROW_PADDING_PIXELS = 3;

//  What every output pixel holds before a conversion. Its alpha is 0x12. The kernels
//  always write alpha 0xff, so a converted pixel never equals it.
constexpr uint32_t UNWRITTEN_PIXEL = 0x12345678;



//  One plane of a YUV frame: "rows" rows of "row_bytes" bytes, in a guard-page buffer.
//  Each row except the last has INPUT_ROW_PADDING_BYTES of padding after it. The last
//  row ends right before the guard page, so a kernel that reads past the end of the
//  plane crashes the test.
class YUVPlane{
public:
    YUVPlane(size_t row_bytes, size_t rows)
        : m_bytes_per_row(row_bytes + INPUT_ROW_PADDING_BYTES)
        , m_bytes((rows - 1) * m_bytes_per_row + row_bytes)
    {}

    const uint8_t* data() const{ return m_bytes.data(); }
    size_t bytes_per_row() const{ return m_bytes_per_row; }

    //  Given a byte position in a row and a row, return a reference to that byte.
    uint8_t& byte_at(size_t column, size_t row){
        return m_bytes[row * m_bytes_per_row + column];
    }

    //  Set every byte, padding included, to a random value from "generator".
    void fill_random(std::mt19937& generator){
        std::uniform_int_distribution<int> byte_distribution(0, 255);
        for (size_t c = 0; c < m_bytes.size(); c++){
            m_bytes[c] = (uint8_t)byte_distribution(generator);
        }
    }

private:
    size_t m_bytes_per_row;
    GuardPageBuffer<uint8_t> m_bytes;
};



//  An RGB32 image of "width" x "height" pixels for the kernels to write, in a guard-page
//  buffer. Each row except the last has OUTPUT_ROW_PADDING_PIXELS of padding after it,
//  and the last row ends right before the guard page. Every pixel, padding included,
//  starts as UNWRITTEN_PIXEL, so `find_written_padding()` can catch a kernel that writes
//  past the end of a row.
class RGBOutputImage{
public:
    RGBOutputImage(size_t width, size_t height)
        : m_width(width)
        , m_height(height)
        , m_pixels_per_row(width + OUTPUT_ROW_PADDING_PIXELS)
        , m_pixels((height - 1) * m_pixels_per_row + width)
    {
        for (size_t c = 0; c < m_pixels.size(); c++){
            m_pixels[c] = UNWRITTEN_PIXEL;
        }
    }

    uint32_t* data(){ return m_pixels.data(); }
    size_t bytes_per_row() const{ return m_pixels_per_row * sizeof(uint32_t); }
    uint32_t pixel(size_t x, size_t y) const{ return m_pixels[y * m_pixels_per_row + x]; }

    //  Return an error message for the first padding pixel that is no longer
    //  UNWRITTEN_PIXEL, or "" if the kernel left all the padding alone.
    std::string find_written_padding() const{
        for (size_t y = 0; y + 1 < m_height; y++){
            for (size_t x = m_width; x < m_pixels_per_row; x++){
                if (pixel(x, y) != UNWRITTEN_PIXEL){
                    return std::format("wrote {:08x} into the padding after row {}.", pixel(x, y), y);
                }
            }
        }
        return "";
    }

private:
    size_t m_width;
    size_t m_height;
    size_t m_pixels_per_row;
    GuardPageBuffer<uint32_t> m_pixels;
};



//  A YUV frame of "width" x "height" pixels in one of the `YUVLayout`s, for the kernels
//  to read. "width" and "height" must be even.
class YUVFrame{
public:
    YUVFrame(YUVLayout layout, size_t width, size_t height)
        : m_layout(layout)
        , m_width(width)
        , m_height(height)
    {
        const size_t chroma_width = width / CHROMA_SUBSAMPLING;
        const size_t chroma_height = height / CHROMA_SUBSAMPLING;
        switch (layout){
        case YUVLayout::YUY2:
        case YUVLayout::UYVY:
            m_planes.emplace_back(chroma_width * PACKED_PAIR_BYTES, height);
            break;
        case YUVLayout::YUV420P:
            m_planes.emplace_back(width, height);
            m_planes.emplace_back(chroma_width, chroma_height);
            m_planes.emplace_back(chroma_width, chroma_height);
            break;
        case YUVLayout::NV12:
        case YUVLayout::NV21:
            m_planes.emplace_back(width, height);
            m_planes.emplace_back(chroma_width * CHROMA_PAIR_BYTES, chroma_height);
            break;
        }
    }

    //  Given a pixel, return a reference to the byte that holds its Y.
    uint8_t& Y_byte(size_t x, size_t y){
        switch (m_layout){
        case YUVLayout::YUY2:
            //  Y0 Cb Y1 Cr: the Ys are the even bytes.
            return m_planes[0].byte_at(x * 2, y);
        case YUVLayout::UYVY:
            //  Cb Y0 Cr Y1: the Ys are the odd bytes.
            return m_planes[0].byte_at(x * 2 + 1, y);
        default:
            return m_planes[0].byte_at(x, y);
        }
    }

    //  Given a pixel, return a reference to the byte that holds its Cb. Pixels that share
    //  chroma get the same byte: a pair of pixels in 4:2:2, a 2x2 block in 4:2:0.
    uint8_t& Cb_byte(size_t x, size_t y){
        const size_t chroma_x = x / CHROMA_SUBSAMPLING;
        const size_t chroma_y = y / CHROMA_SUBSAMPLING;
        switch (m_layout){
        case YUVLayout::YUY2:
            return m_planes[0].byte_at(chroma_x * PACKED_PAIR_BYTES + 1, y);
        case YUVLayout::UYVY:
            return m_planes[0].byte_at(chroma_x * PACKED_PAIR_BYTES + 0, y);
        case YUVLayout::YUV420P:
            return m_planes[1].byte_at(chroma_x, chroma_y);
        case YUVLayout::NV12:
            return m_planes[1].byte_at(chroma_x * CHROMA_PAIR_BYTES + 0, chroma_y);
        case YUVLayout::NV21:
            return m_planes[1].byte_at(chroma_x * CHROMA_PAIR_BYTES + 1, chroma_y);
        }
        return m_planes[0].byte_at(0, 0);
    }

    //  Given a pixel, return a reference to the byte that holds its Cr. Pixels that share
    //  chroma get the same byte, like `Cb_byte()`.
    uint8_t& Cr_byte(size_t x, size_t y){
        const size_t chroma_x = x / CHROMA_SUBSAMPLING;
        const size_t chroma_y = y / CHROMA_SUBSAMPLING;
        switch (m_layout){
        case YUVLayout::YUY2:
            return m_planes[0].byte_at(chroma_x * PACKED_PAIR_BYTES + 3, y);
        case YUVLayout::UYVY:
            return m_planes[0].byte_at(chroma_x * PACKED_PAIR_BYTES + 2, y);
        case YUVLayout::YUV420P:
            return m_planes[2].byte_at(chroma_x, chroma_y);
        case YUVLayout::NV12:
            return m_planes[1].byte_at(chroma_x * CHROMA_PAIR_BYTES + 1, chroma_y);
        case YUVLayout::NV21:
            return m_planes[1].byte_at(chroma_x * CHROMA_PAIR_BYTES + 0, chroma_y);
        }
        return m_planes[0].byte_at(0, 0);
    }

    //  Set every byte of every plane, padding included, to a random value from "generator".
    void fill_random(std::mt19937& generator){
        for (YUVPlane& plane : m_planes){
            plane.fill_random(generator);
        }
    }

    //  Convert the frame into "output" with `implementation`'s function for this layout.
    void convert(
        const YUVConversionImplementation& implementation,
        const YUVCoefficients& coefficients,
        RGBOutputImage& output
    ) const{
        switch (m_layout){
        case YUVLayout::YUY2:
            implementation.convert_YUY2(
                m_width, m_height,
                m_planes[0].data(), m_planes[0].bytes_per_row(),
                output.data(), output.bytes_per_row(),
                coefficients
            );
            return;
        case YUVLayout::UYVY:
            implementation.convert_UYVY(
                m_width, m_height,
                m_planes[0].data(), m_planes[0].bytes_per_row(),
                output.data(), output.bytes_per_row(),
                coefficients
            );
            return;
        case YUVLayout::YUV420P:
            implementation.convert_YUV420P(
                m_width, m_height,
                m_planes[0].data(), m_planes[0].bytes_per_row(),
                m_planes[1].data(), m_planes[1].bytes_per_row(),
                m_planes[2].data(), m_planes[2].bytes_per_row(),
                output.data(), output.bytes_per_row(),
                coefficients
            );
            return;
        case YUVLayout::NV12:
        case YUVLayout::NV21:
            implementation.convert_NV12(
                m_width, m_height,
                m_planes[0].data(), m_planes[0].bytes_per_row(),
                m_planes[1].data(), m_planes[1].bytes_per_row(),
                m_layout == YUVLayout::NV21,
                output.data(), output.bytes_per_row(),
                coefficients
            );
            return;
        }
    }

private:
    YUVLayout m_layout;
    size_t m_width;
    size_t m_height;
    std::vector<YUVPlane> m_planes;
};



//  A YCbCr color and the RGB color it stands for.
struct GoldenColor{
    uint8_t Y;
    uint8_t Cb;
    uint8_t Cr;
    uint8_t R;
    uint8_t G;
    uint8_t B;
};

//  The golden colors of one color standard: a color matrix and a range.
struct GoldenColorTable{
    std::string name;
    YUVColorSpace color_space;
    YUVColorRange color_range;
    std::vector<GoldenColor> colors;
};

//  Each table has:
//    - 100% color bars: white, the 3 primary and 3 secondary colors at full strength, and
//      black. Their YCbCr is the standard's equations rounded to 8 bits. The limited
//      range ones are the usual published color bar values.
//    - Grays, with Cb = Cr = 128. They differ only in Y, so the pixels of a block that
//      shares one Cb and Cr can still have different colors.
//    - 2 colors outside the range real video uses. Their RGB is clamped to 0-255. With
//      limited range, Y = 255 and Cb = 255 makes the 16-bit sum for B overflow, and the
//      kernels must saturate it to 255 instead of wrapping it to a small number.
//  The RGB of the grays and of the out of range colors is the standard's equations,
//  rounded and clamped.
const std::vector<GoldenColorTable> GOLDEN_COLOR_TABLES{
    {
        "BT.601 limited", YUVColorSpace::BT601, YUVColorRange::Limited, {
            //  Y   Cb   Cr     R    G    B
            {235, 128, 128,   255, 255, 255},   //  white
            {210,  16, 146,   255, 255,   0},   //  yellow
            {170, 166,  16,     0, 255, 255},   //  cyan
            {145,  54,  34,     0, 255,   0},   //  green
            {106, 202, 222,   255,   0, 255},   //  magenta
            { 81,  90, 240,   255,   0,   0},   //  red
            { 41, 240, 110,     0,   0, 255},   //  blue
            { 16, 128, 128,     0,   0,   0},   //  black
            { 35, 128, 128,    22,  22,  22},   //  gray
            {126, 128, 128,   128, 128, 128},   //  gray
            {180, 128, 128,   191, 191, 191},   //  gray
            {255, 255, 128,   255, 229, 255},   //  out of range
            {  0,   0,   0,     0, 136,   0},   //  out of range
        }
    },
    {
        "BT.601 full", YUVColorSpace::BT601, YUVColorRange::Full, {
            //  Y   Cb   Cr     R    G    B
            {255, 128, 128,   255, 255, 255},   //  white
            {226,   0, 149,   255, 255,   0},   //  yellow
            {179, 171,   0,     0, 255, 255},   //  cyan
            {150,  44,  21,     0, 255,   0},   //  green
            {105, 212, 235,   255,   0, 255},   //  magenta
            { 76,  85, 255,   255,   0,   0},   //  red
            { 29, 255, 107,     0,   0, 255},   //  blue
            {  0, 128, 128,     0,   0,   0},   //  black
            { 37, 128, 128,    37,  37,  37},   //  gray
            {128, 128, 128,   128, 128, 128},   //  gray
            {200, 128, 128,   200, 200, 200},   //  gray
            {255, 255, 128,   255, 211, 255},   //  out of range
            {  0,   0,   0,     0, 135,   0},   //  out of range
        }
    },
    {
        "BT.709 limited", YUVColorSpace::BT709, YUVColorRange::Limited, {
            //  Y   Cb   Cr     R    G    B
            {235, 128, 128,   255, 255, 255},   //  white
            {219,  16, 138,   255, 255,   0},   //  yellow
            {188, 154,  16,     0, 255, 255},   //  cyan
            {173,  42,  26,     0, 255,   0},   //  green
            { 78, 214, 230,   255,   0, 255},   //  magenta
            { 63, 102, 240,   255,   0,   0},   //  red
            { 32, 240, 118,     0,   0, 255},   //  blue
            { 16, 128, 128,     0,   0,   0},   //  black
            { 35, 128, 128,    22,  22,  22},   //  gray
            {126, 128, 128,   128, 128, 128},   //  gray
            {180, 128, 128,   191, 191, 191},   //  gray
            {255, 255, 128,   255, 251, 255},   //  out of range
            {  0,   0,   0,     0,  77,   0},   //  out of range
        }
    },
    {
        "BT.709 full", YUVColorSpace::BT709, YUVColorRange::Full, {
            //  Y   Cb   Cr     R    G    B
            {255, 128, 128,   255, 255, 255},   //  white
            {237,   0, 140,   255, 255,   0},   //  yellow
            {201, 157,   0,     0, 255, 255},   //  cyan
            {182,  30,  12,     0, 255,   0},   //  green
            { 73, 226, 244,   255,   0, 255},   //  magenta
            { 54,  99, 255,   255,   0,   0},   //  red
            { 18, 255, 116,     0,   0, 255},   //  blue
            {  0, 128, 128,     0,   0,   0},   //  black
            { 37, 128, 128,    37,  37,  37},   //  gray
            {128, 128, 128,   128, 128, 128},   //  gray
            {200, 128, 128,   200, 200, 200},   //  gray
            {255, 255, 128,   255, 231, 255},   //  out of range
            {  0,   0,   0,     0,  84,   0},   //  out of range
        }
    },
};

//  How far a converted channel may be from its golden value. The kernels round the
//  color matrix to 6-bit fixed point, and the golden YCbCr values are rounded to 8 bits,
//  so a right conversion can be off by up to 3. A wrong matrix, a wrong range or swapped
//  Cb and Cr each put some golden color off by 19 or more.
constexpr int GOLDEN_TOLERANCE = 3;

//  The widest SIMD loop converts 64 pixels at a time (AVX512-VBMI). NEON and AVX2 convert
//  32, and SSE4.1 16. Each leaves the rest of the row to a scalar tail. Every even width
//  up to 3 of the widest loops tests each loop with no full step, one step and several
//  steps, and with every tail length.
constexpr size_t WIDEST_SIMD_PIXELS = 64;
constexpr size_t MAX_TEST_WIDTH = 3 * WIDEST_SIMD_PIXELS;

//  The 4:2:0 kernels convert 2 rows at a time. Test 1 and 3 pairs of rows.
const size_t TEST_HEIGHTS[] = {2, 6};

//  Coefficients that `yuv_kernels_are_exact()` rejects: y_mult and cr_r don't fit a
//  signed byte. The SIMD kernels must hand these to the Default implementation.
//  `yuv_coefficients()` never returns coefficients like these.
const YUVCoefficients COEFFICIENTS_OUTSIDE_BYTE_MATH{
    .y_offset = 16,
    .y_mult = 200,
    .cr_r = 150,
    .cb_g = 25,
    .cr_g = 52,
    .cb_b = 129,
};



//  Given golden colors, return them grouped by chroma: each group holds the colors with
//  one Cb and Cr. For example, white, black and the grays share Cb = Cr = 128.
std::vector<std::vector<GoldenColor>> group_colors_by_chroma(const std::vector<GoldenColor>& colors){
    std::vector<std::vector<GoldenColor>> chroma_groups;
    for (const GoldenColor& color : colors){
        auto iter = std::find_if(
            chroma_groups.begin(), chroma_groups.end(),
            [&](const std::vector<GoldenColor>& group){
                return group[0].Cb == color.Cb && group[0].Cr == color.Cr;
            }
        );
        if (iter == chroma_groups.end()){
            chroma_groups.push_back({color});
        }else{
            iter->push_back(color);
        }
    }
    return chroma_groups;
}

//  Given the chroma groups from `group_colors_by_chroma()`, return the golden color of
//  pixel (x, y) in a frame "width" pixels wide. Each 2x2 block of pixels takes its colors
//  from the next group, so pixels that share chroma, in 4:2:2 or 4:2:0, always have the
//  same Cb and Cr. When the group has more than one color, the pixels of the block take
//  different ones.
const GoldenColor& get_golden_color(
    const std::vector<std::vector<GoldenColor>>& chroma_groups,
    size_t width, size_t x, size_t y
){
    const size_t blocks_per_row = width / CHROMA_SUBSAMPLING;
    const size_t block_index = (y / CHROMA_SUBSAMPLING) * blocks_per_row + x / CHROMA_SUBSAMPLING;
    const size_t index_in_block = (y % CHROMA_SUBSAMPLING) * CHROMA_SUBSAMPLING + x % CHROMA_SUBSAMPLING;
    const std::vector<GoldenColor>& group = chroma_groups[block_index % chroma_groups.size()];
    return group[(block_index + index_in_block) % group.size()];
}

//  Given a converted pixel and its golden color, return whether alpha is 255 and each of
//  R, G and B is within GOLDEN_TOLERANCE of the golden value.
bool is_near_golden(uint32_t pixel, const GoldenColor& golden){
    auto is_near = [](uint32_t channel, uint8_t golden_channel){
        return std::abs((int)channel - (int)golden_channel) <= GOLDEN_TOLERANCE;
    };
    return (pixel >> 24) == 0xff
        && is_near((pixel >> 16) & 0xff, golden.R)
        && is_near((pixel >> 8) & 0xff, golden.G)
        && is_near(pixel & 0xff, golden.B);
}

//  Given an implementation, a layout, a frame size and a golden table, convert a frame of
//  the table's golden colors, placed by `get_golden_color()`. Return an error message for
//  the first pixel that fails `is_near_golden()` or for padding the kernel wrote, or ""
//  if there is neither.
std::string check_golden_colors(
    const YUVConversionImplementation& implementation, YUVLayout layout,
    size_t width, size_t height, const GoldenColorTable& table
){
    const std::vector<std::vector<GoldenColor>> chroma_groups = group_colors_by_chroma(table.colors);

    YUVFrame frame(layout, width, height);
    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            const GoldenColor& golden = get_golden_color(chroma_groups, width, x, y);
            frame.Y_byte(x, y) = golden.Y;
            frame.Cb_byte(x, y) = golden.Cb;
            frame.Cr_byte(x, y) = golden.Cr;
        }
    }

    RGBOutputImage output(width, height);
    frame.convert(implementation, yuv_coefficients(table.color_space, table.color_range), output);

    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            const GoldenColor& golden = get_golden_color(chroma_groups, width, x, y);
            const uint32_t pixel = output.pixel(x, y);
            if (!is_near_golden(pixel, golden)){
                return std::format(
                    "{} golden colors, {}x{} frame, pixel ({}, {}): YCbCr ({}, {}, {}) gave {:08x}, "
                    "expected RGB ({}, {}, {}) within {}.",
                    table.name, width, height, x, y,
                    (int)golden.Y, (int)golden.Cb, (int)golden.Cr, pixel,
                    (int)golden.R, (int)golden.G, (int)golden.B, GOLDEN_TOLERANCE
                );
            }
        }
    }

    const std::string padding_error = output.find_written_padding();
    if (!padding_error.empty()){
        return std::format("{} golden colors, {}x{} frame: {}", table.name, width, height, padding_error);
    }
    return "";
}

//  Given an implementation, a layout, a frame size and coefficients named
//  "coefficients_name" in errors, convert a frame of random bytes with the coefficients.
//  Return an error message for the first pixel that differs from `yuv_to_rgb32()` of its
//  own Y, Cb and Cr or for padding the kernel wrote, or "" if there is neither.
std::string check_random_frame(
    const YUVConversionImplementation& implementation, YUVLayout layout,
    size_t width, size_t height,
    const YUVCoefficients& coefficients, const std::string& coefficients_name,
    std::mt19937& generator
){
    YUVFrame frame(layout, width, height);
    frame.fill_random(generator);

    RGBOutputImage output(width, height);
    frame.convert(implementation, coefficients, output);

    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            const uint8_t Y = frame.Y_byte(x, y);
            const uint8_t Cb = frame.Cb_byte(x, y);
            const uint8_t Cr = frame.Cr_byte(x, y);
            const uint32_t expected = yuv_to_rgb32(Y, Cb, Cr, coefficients);
            const uint32_t pixel = output.pixel(x, y);
            if (pixel != expected){
                return std::format(
                    "{} random frame, {}x{}, pixel ({}, {}): YCbCr ({}, {}, {}) gave {:08x}, expected {:08x}.",
                    coefficients_name, width, height, x, y, (int)Y, (int)Cb, (int)Cr, pixel, expected
                );
            }
        }
    }

    const std::string padding_error = output.find_written_padding();
    if (!padding_error.empty()){
        return std::format("{} random frame, {}x{}: {}", coefficients_name, width, height, padding_error);
    }
    return "";
}



//  Check one implementation of the YUV kernels on one layout: for every test frame size
//  and every golden table, run `check_golden_colors()` and `check_random_frame()`. Also
//  run `check_random_frame()` with `COEFFICIENTS_OUTSIDE_BYTE_MATH`, and check that the
//  SIMD kernels can use their fast math with the coefficients of every golden table.
class Test_YUVConversion : public UnitTest{
public:
    Test_YUVConversion(const YUVConversionImplementation& implementation, YUVLayout layout)
        : UnitTest("Kernels::YUVConversion - " + implementation.name + " - " + get_layout_name(layout))
        , m_implementation(implementation)
        , m_layout(layout)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        //  Check that the SIMD kernels use their fast math with every standard. If they
        //  didn't, they would hand every frame to the Default implementation and still
        //  pass the tests below.
        for (const GoldenColorTable& table : GOLDEN_COLOR_TABLES){
            if (!yuv_kernels_are_exact(yuv_coefficients(table.color_space, table.color_range))){
                return "Error: the SIMD kernels can't use their fast math with the " + table.name + " coefficients.";
            }
        }

        std::mt19937 generator(42);
        for (size_t height : TEST_HEIGHTS){
            for (size_t width = CHROMA_SUBSAMPLING; width <= MAX_TEST_WIDTH; width += CHROMA_SUBSAMPLING){
                for (const GoldenColorTable& table : GOLDEN_COLOR_TABLES){
                    std::string error = check_golden_colors(m_implementation, m_layout, width, height, table);
                    if (error.empty()){
                        error = check_random_frame(
                            m_implementation, m_layout, width, height,
                            yuv_coefficients(table.color_space, table.color_range), table.name,
                            generator
                        );
                    }
                    if (!error.empty()){
                        return "Error: " + error;
                    }
                }
                const std::string error = check_random_frame(
                    m_implementation, m_layout, width, height,
                    COEFFICIENTS_OUTSIDE_BYTE_MATH, "Outside byte math",
                    generator
                );
                if (!error.empty()){
                    return "Error: " + error;
                }
            }
        }
        return true;
    }

private:
    YUVConversionImplementation m_implementation;
    YUVLayout m_layout;
};



//  Given the suffix of an implementation, return its `YUVConversionImplementation`.
#define PA_MAKE_YUV_IMPLEMENTATION(suffix) \
    YUVConversionImplementation{ \
        #suffix, \
        convert_YUY2_to_RGB32_##suffix, \
        convert_UYVY_to_RGB32_##suffix, \
        convert_YUV420P_to_RGB32_##suffix, \
        convert_NV12_to_RGB32_##suffix, \
    }


}



void add_tests_YUVConversion(UnitTestDatabase& database){
    std::vector<YUVConversionImplementation> implementations{
        PA_MAKE_YUV_IMPLEMENTATION(Default),
    };
#ifdef PA_AutoDispatch_x64_08_Nehalem
    if (CPU_CAPABILITY_CURRENT.OK_08_Nehalem){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(x64_SSE41));
    }
#endif
#ifdef PA_AutoDispatch_x64_13_Haswell
    if (CPU_CAPABILITY_CURRENT.OK_13_Haswell){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(x64_AVX2));
    }
#endif
#ifdef PA_AutoDispatch_x64_19_IceLake
    if (CPU_CAPABILITY_CURRENT.OK_19_IceLake){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(x64_AVX512VBMI));
    }
#endif
#ifdef PA_AutoDispatch_arm64_13_NEON
    if (CPU_CAPABILITY_CURRENT.OK_13_NEON){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(arm64_NEON));
    }
#endif

    for (const YUVConversionImplementation& implementation : implementations){
        for (YUVLayout layout : ALL_YUV_LAYOUTS){
            database.add<Test_YUVConversion>(implementation, layout);
        }
    }
}

#undef PA_MAKE_YUV_IMPLEMENTATION



}
}
