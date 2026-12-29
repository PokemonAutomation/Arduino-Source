/*  Image Filters RGB32 Euclidean Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Checks every ISA's Euclidean distance filters against a scalar reference.
 *  A pixel is in range when the sum of the squared differences of its R, G
 *  and B to the expected color is <= the squared distance limit (rounded down
 *  to an integer). Alpha is ignored.
 *
 *  Most test pixels sit exactly at, one below, or one above the squared limit,
 *  so an implementation that gets the boundary wrong fails. The pixels are either
 *  near one expected color, or any color with expected colors across the RGB cube,
 *  so the channel differences and squared distances reach their largest values.
 *
 */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/CpuId/CpuId.h"
#include "Common/Cpp/Containers/AlignedVector.tpp"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels/BinaryMatrix/Kernels_BinaryMatrix.h"
#include "Kernels/BinaryImageFilters/Kernels_BinaryImage_BasicFilters.h"
#include "Kernels_ImageFilter_RGB32_Euclidean_Tests.h"

namespace PokemonAutomation{
namespace Kernels{



using FilterRgb32Euclidean = size_t (*)(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
using ToBlackWhiteRgb32Euclidean = size_t (*)(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
using CompressRgb32Euclidean = void (*)(
    const uint32_t* image, size_t bytes_per_row,
    PackedBinaryMatrix_IB& matrix,
    uint32_t expected, double max_euclidean_distance
);

size_t filter_rgb32_euclidean_Default(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
size_t to_blackwhite_rgb32_euclidean_Default(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
#ifdef PA_AutoDispatch_x64_08_Nehalem
size_t filter_rgb32_euclidean_x64_SSE42(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
size_t to_blackwhite_rgb32_euclidean_x64_SSE42(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
#endif
#ifdef PA_AutoDispatch_x64_13_Haswell
size_t filter_rgb32_euclidean_x64_AVX2(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
size_t to_blackwhite_rgb32_euclidean_x64_AVX2(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
#endif
#ifdef PA_AutoDispatch_x64_17_Skylake
size_t filter_rgb32_euclidean_x64_AVX512(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
size_t to_blackwhite_rgb32_euclidean_x64_AVX512(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
#endif
#ifdef PA_AutoDispatch_arm64_13_NEON
size_t filter_rgb32_euclidean_ARM64_NEON(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
size_t to_blackwhite_rgb32_euclidean_ARM64_NEON(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
void compress_rgb32_to_binary_euclidean_64x8_arm64_NEON(
    const uint32_t* image, size_t bytes_per_row,
    PackedBinaryMatrix_IB& matrix,
    uint32_t expected, double max_euclidean_distance
);
#endif
#ifdef PA_AutoDispatch_arm64_18_DotProd
//  The DotProd level, in the *_arm64_NEON_DotProd.cpp files.
size_t filter_rgb32_euclidean_ARM64_NEON_DotProd(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);
size_t to_blackwhite_rgb32_euclidean_ARM64_NEON_DotProd(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);
void compress_rgb32_to_binary_euclidean_64x8_arm64_NEON_DotProd(
    const uint32_t* image, size_t bytes_per_row,
    PackedBinaryMatrix_IB& matrix,
    uint32_t expected, double max_euclidean_distance
);
#endif



namespace{

//  R = 122, G = 128, B = 134: every test offset (at most 120 per channel)
//  stays inside 0..255.
const uint32_t EXPECTED_COLOR = 0xff7a8086;
const int MAX_OFFSET = 120;
const uint32_t REPLACEMENT_COLOR = 0x13572468;

const double MAX_DISTANCES[] = {0.0, 1.0, 50.0, 100.5};

//  Expected colors for the full-range cases: black, white, other corners of the RGB cube,
//  a middle gray and an uneven color. Their alpha bytes differ, which must not matter.
const uint32_t FULL_RANGE_COLORS[] = {
    0x00000000, 0xffffffff, 0x80ff00ff, 0x7f00ff00, 0xff808080, 0x2ac813f1,
};
//  Distance limits up to and beyond the largest distance, sqrt(3 * 255^2) = 441.67...,
//  where every pixel is in range. 441.673^2 rounds down to exactly 3 * 255^2 = 195075.
const double FULL_RANGE_DISTANCES[] = {
    0.0, 1.0, 127.5, 255.0, 300.0, 400.0, 441.0, 441.673, 442.0, 1000.0,
};

//  Widths around the SIMD vector sizes (4, 8, 16 pixels) and the binary
//  matrix tile width (64 pixels), so the full words and the partial tails
//  both see boundary pixels.
const size_t TEST_SIZES[][2] = {
    {1, 1}, {2, 1}, {3, 2}, {4, 2}, {5, 3}, {7, 2}, {8, 2}, {9, 3},
    {15, 2}, {16, 2}, {17, 3}, {31, 2}, {32, 2}, {33, 2},
    {47, 2}, {48, 2}, {49, 2},
    {63, 2}, {64, 2}, {65, 3}, {95, 2}, {96, 2}, {97, 2}, {100, 3},
    {127, 2}, {128, 2}, {129, 3}, {191, 2}, {200, 5}, {255, 2}, {256, 2},
};

struct Offset{
    int r;
    int g;
    int b;
};

//  One expected color and distance limit to test. `full_range` picks the test pixels:
//    - false: colors near `EXPECTED_COLOR` (at most `MAX_OFFSET` per channel), the way the
//      filters are used in practice.
//    - true: any color, so the channel differences reach 255 and the squared distances
//      reach their largest value, 3 * 255^2 = 195075. A kernel whose squares or sums do
//      not fit their lanes fails these.
struct TestCase{
    uint32_t expected;
    double max_distance;
    bool full_range;
};
std::vector<TestCase> make_test_cases(){
    std::vector<TestCase> cases;
    for (double max_distance : MAX_DISTANCES){
        cases.push_back({EXPECTED_COLOR, max_distance, false});
    }
    for (uint32_t expected : FULL_RANGE_COLORS){
        for (double max_distance : FULL_RANGE_DISTANCES){
            cases.push_back({expected, max_distance, true});
        }
    }
    return cases;
}

uint32_t squared_limit(const TestCase& test_case){
    return (uint32_t)(test_case.max_distance * test_case.max_distance);
}
int channel(uint32_t pixel, int shift){
    return (int)((pixel >> shift) & 0xff);
}
uint32_t distance_squared(uint32_t pixel, uint32_t expected){
    int r = channel(pixel, 16) - channel(expected, 16);
    int g = channel(pixel,  8) - channel(expected,  8);
    int b = channel(pixel,  0) - channel(expected,  0);
    return (uint32_t)(r * r + g * g + b * b);
}

//  Up to "limit" RGB offsets whose squared length is exactly "target", for pixels near
//  `EXPECTED_COLOR`.
void add_offsets(std::vector<Offset>& offsets, uint32_t target, size_t limit){
    size_t added = 0;
    for (int r = 0; r <= MAX_OFFSET && (uint32_t)(r * r) <= target; r++){
        for (int g = 0; g <= MAX_OFFSET && (uint32_t)(r * r + g * g) <= target; g++){
            uint32_t left = target - (uint32_t)(r * r + g * g);
            int b = (int)std::lround(std::sqrt((double)left));
            if (b > MAX_OFFSET || (uint32_t)(b * b) != left){
                continue;
            }
            //  Same length with other signs and channel orders.
            offsets.push_back({ r,  g,  b});
            offsets.push_back({-r,  g, -b});
            offsets.push_back({ g, -b,  r});
            offsets.push_back({-b, -r, -g});
            added += 4;
            if (added >= limit){
                return;
            }
        }
    }
}

//  Up to "limit" RGB offsets from `expected` whose squared length is exactly "target",
//  where `expected` plus the offset stays inside 0..255 in every channel. Each channel
//  difference (0 to 255) goes up or down from `expected`, at random where both fit. The
//  search visits the R and G differences in a random order, so that the offsets found
//  first are not all small in R.
void add_full_range_offsets(
    std::vector<Offset>& offsets, uint32_t expected, uint32_t target, size_t limit,
    std::mt19937& generator
){
    if (target > 3 * 255 * 255){
        return;
    }
    //  +d or -d, so that the expected channel `e` plus it stays inside 0..255. 256 if
    //  neither fits.
    auto pick_sign = [&](int e, int d){
        bool up = e + d <= 255;
        bool down = e - d >= 0;
        if (up && down){
            return generator() % 2 ? d : -d;
        }
        return up ? d : down ? -d : 256;
    };
    std::vector<int> order(256);
    std::iota(order.begin(), order.end(), 0);
    std::shuffle(order.begin(), order.end(), generator);

    size_t added = 0;
    for (int r : order){
        if ((uint32_t)(r * r) > target){
            continue;
        }
        int dr = pick_sign(channel(expected, 16), r);
        if (dr == 256){
            continue;
        }
        for (int g : order){
            if ((uint32_t)(r * r + g * g) > target){
                continue;
            }
            int dg = pick_sign(channel(expected, 8), g);
            if (dg == 256){
                continue;
            }
            uint32_t left = target - (uint32_t)(r * r + g * g);
            int b = (int)std::lround(std::sqrt((double)left));
            if (b > 255 || (uint32_t)(b * b) != left){
                continue;
            }
            int db = pick_sign(channel(expected, 0), b);
            if (db == 256){
                continue;
            }
            offsets.push_back({dr, dg, db});
            if (++added >= limit){
                return;
            }
        }
    }
}

//  The offsets from the expected color of the pixels that sit exactly at, one below and
//  one above the squared limit of `test_case`. Most test pixels use one of them, so an
//  implementation that gets the boundary wrong fails. Full-range cases beyond the largest
//  distance have none.
std::vector<Offset> make_boundary_offsets(const TestCase& test_case){
    const uint32_t limit = squared_limit(test_case);
    std::vector<Offset> boundary;
    if (!test_case.full_range){
        if (limit > 0){
            add_offsets(boundary, limit - 1, 16);
        }
        add_offsets(boundary, limit, 16);
        add_offsets(boundary, limit + 1, 16);
        return boundary;
    }
    std::mt19937 generator(test_case.expected ^ limit);
    if (limit > 0){
        add_full_range_offsets(boundary, test_case.expected, limit - 1, 16, generator);
    }
    add_full_range_offsets(boundary, test_case.expected, limit, 16, generator);
    add_full_range_offsets(boundary, test_case.expected, limit + 1, 16, generator);
    return boundary;
}

//  A test image for `test_case`. Three in four pixels are the expected color plus one of
//  the `boundary` offsets. The rest are random colors: near the expected color, or any
//  color for full-range cases (all of them, if there are no boundary offsets). Alpha is
//  random.
AlignedVector<uint32_t> make_image(
    const TestCase& test_case, const std::vector<Offset>& boundary,
    size_t width, size_t height
){
    int spread = std::min((int)test_case.max_distance + 2, MAX_OFFSET);

    std::mt19937 generator((unsigned)(
        width * 1000003u + height * 7919u + squared_limit(test_case) + test_case.expected
    ));
    std::uniform_int_distribution<size_t> pick(0, boundary.empty() ? 0 : boundary.size() - 1);
    std::uniform_int_distribution<int> coin(0, 3);
    std::uniform_int_distribution<int> random_offset(-spread, spread);
    std::uniform_int_distribution<uint32_t> random_byte(0, 255);

    AlignedVector<uint32_t> image(width * height);
    for (size_t c = 0; c < width * height; c++){
        bool use_boundary = !boundary.empty() && coin(generator) != 0;
        uint32_t alpha = random_byte(generator) << 24;
        if (!use_boundary && test_case.full_range){
            uint32_t r = random_byte(generator);
            uint32_t g = random_byte(generator);
            uint32_t b = random_byte(generator);
            image[c] = alpha | (r << 16) | (g << 8) | b;
            continue;
        }
        Offset offset = use_boundary
            ? boundary[pick(generator)]
            : Offset{random_offset(generator), random_offset(generator), random_offset(generator)};
        uint32_t r = (uint32_t)(channel(test_case.expected, 16) + offset.r);
        uint32_t g = (uint32_t)(channel(test_case.expected,  8) + offset.g);
        uint32_t b = (uint32_t)(channel(test_case.expected,  0) + offset.b);
        image[c] = alpha | (r << 16) | (g << 8) | b;
    }
    return image;
}

std::string hex(uint32_t x){
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%08x", x);
    return buffer;
}
std::string describe_case(const TestCase& test_case, size_t width, size_t height){
    //  std::format uses the same "g" presentation for doubles as %g.
    return std::format(
        "expected color {}, max distance {}, {}x{}",
        hex(test_case.expected), test_case.max_distance, width, height
    );
}
std::string describe_pixel(const TestCase& test_case, uint32_t pixel, size_t x, size_t y){
    return "pixel " + hex(pixel) + " at (" + std::to_string(x) + ", " + std::to_string(y) +
        "), distance squared " + std::to_string(distance_squared(pixel, test_case.expected)) +
        ", limit " + std::to_string(squared_limit(test_case));
}



class Test_FilterRgb32Euclidean : public UnitTest{
public:
    Test_FilterRgb32Euclidean(
        const std::string& arch_str,
        FilterRgb32Euclidean filter,
        ToBlackWhiteRgb32Euclidean to_blackwhite
    )
        : UnitTest("Kernels::RGB32Euclidean - filter_" + arch_str)
        , m_filter(filter)
        , m_to_blackwhite(to_blackwhite)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        for (const TestCase& test_case : make_test_cases()){
            const uint32_t limit = squared_limit(test_case);
            const std::vector<Offset> boundary = make_boundary_offsets(test_case);
            for (const auto& size : TEST_SIZES){
                scope.throw_if_cancelled();
                const size_t width = size[0];
                const size_t height = size[1];
                const size_t bytes_per_row = width * sizeof(uint32_t);
                const std::string name = describe_case(test_case, width, height);

                AlignedVector<uint32_t> in = make_image(test_case, boundary, width, height);
                AlignedVector<uint32_t> out(width * height);

                size_t expected_count = 0;
                for (size_t c = 0; c < width * height; c++){
                    expected_count += distance_squared(in[c], test_case.expected) <= limit;
                }

                for (bool replace_color_within_range : {true, false}){
                    size_t count = m_filter(
                        in.data(), bytes_per_row, width, height,
                        out.data(), bytes_per_row,
                        REPLACEMENT_COLOR, replace_color_within_range,
                        test_case.expected, test_case.max_distance
                    );
                    if (count != expected_count){
                        return "filter, " + name + ": counted " + std::to_string(count) +
                            " pixels in range, expected " + std::to_string(expected_count);
                    }
                    for (size_t c = 0; c < width * height; c++){
                        bool in_range = distance_squared(in[c], test_case.expected) <= limit;
                        uint32_t expected = in_range == replace_color_within_range ? REPLACEMENT_COLOR : in[c];
                        if (out[c] != expected){
                            return "filter, " + name + ", " + describe_pixel(test_case, in[c], c % width, c / width) +
                                ": got " + hex(out[c]) + ", expected " + hex(expected);
                        }
                    }
                }

                for (bool in_range_black : {true, false}){
                    size_t count = m_to_blackwhite(
                        in.data(), bytes_per_row, width, height,
                        out.data(), bytes_per_row,
                        in_range_black,
                        test_case.expected, test_case.max_distance
                    );
                    if (count != expected_count){
                        return "to_blackwhite, " + name + ": counted " + std::to_string(count) +
                            " pixels in range, expected " + std::to_string(expected_count);
                    }
                    for (size_t c = 0; c < width * height; c++){
                        bool in_range = distance_squared(in[c], test_case.expected) <= limit;
                        uint32_t expected = in_range == in_range_black ? 0xff000000 : 0xffffffff;
                        if (out[c] != expected){
                            return "to_blackwhite, " + name + ", " + describe_pixel(test_case, in[c], c % width, c / width) +
                                ": got " + hex(out[c]) + ", expected " + hex(expected);
                        }
                    }
                }
            }
        }
        return true;
    }

private:
    FilterRgb32Euclidean m_filter;
    ToBlackWhiteRgb32Euclidean m_to_blackwhite;
};



//  Check `compress` on a binary matrix of `type`. Without `compress`, check
//  `compress_rgb32_to_binary_euclidean()`, which picks the version for the matrix type.
class Test_CompressRgb32Euclidean : public UnitTest{
public:
    Test_CompressRgb32Euclidean(
        const std::string& matrix_str, BinaryMatrixType type,
        CompressRgb32Euclidean compress = compress_rgb32_to_binary_euclidean
    )
        : UnitTest("Kernels::RGB32Euclidean - compress_" + matrix_str)
        , m_type(type)
        , m_compress(compress)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        for (const TestCase& test_case : make_test_cases()){
            const uint32_t limit = squared_limit(test_case);
            const std::vector<Offset> boundary = make_boundary_offsets(test_case);
            for (const auto& size : TEST_SIZES){
                scope.throw_if_cancelled();
                const size_t width = size[0];
                const size_t height = size[1];

                AlignedVector<uint32_t> in = make_image(test_case, boundary, width, height);
                std::unique_ptr<PackedBinaryMatrix_IB> matrix = make_PackedBinaryMatrix(m_type, width, height);
                m_compress(
                    in.data(), width * sizeof(uint32_t), *matrix,
                    test_case.expected, test_case.max_distance
                );

                for (size_t y = 0; y < height; y++){
                    for (size_t x = 0; x < width; x++){
                        uint32_t pixel = in[x + y * width];
                        bool expected = distance_squared(pixel, test_case.expected) <= limit;
                        if (matrix->get(x, y) != expected){
                            return "compress, " + describe_case(test_case, width, height) + ", " +
                                describe_pixel(test_case, pixel, x, y) +
                                ": got " + (expected ? "out of range" : "in range");
                        }
                    }
                }
            }
        }
        return true;
    }

private:
    BinaryMatrixType m_type;
    CompressRgb32Euclidean m_compress;
};

}



void add_tests_ImageFilter_RGB32_Euclidean(UnitTestDatabase& database){
    database.add<Test_FilterRgb32Euclidean>(
        "Default", filter_rgb32_euclidean_Default, to_blackwhite_rgb32_euclidean_Default
    );
    database.add<Test_CompressRgb32Euclidean>("64x4_Default", BinaryMatrixType::i64x4_Default);
#ifdef PA_AutoDispatch_x64_08_Nehalem
    if (CPU_CAPABILITY_CURRENT.OK_08_Nehalem){
        database.add<Test_FilterRgb32Euclidean>(
            "x64_SSE42", filter_rgb32_euclidean_x64_SSE42, to_blackwhite_rgb32_euclidean_x64_SSE42
        );
        database.add<Test_CompressRgb32Euclidean>("64x8_x64_SSE42", BinaryMatrixType::i64x8_x64_SSE42);
    }
#endif
#ifdef PA_AutoDispatch_x64_13_Haswell
    if (CPU_CAPABILITY_CURRENT.OK_13_Haswell){
        database.add<Test_FilterRgb32Euclidean>(
            "x64_AVX2", filter_rgb32_euclidean_x64_AVX2, to_blackwhite_rgb32_euclidean_x64_AVX2
        );
        database.add<Test_CompressRgb32Euclidean>("64x16_x64_AVX2", BinaryMatrixType::i64x16_x64_AVX2);
    }
#endif
#ifdef PA_AutoDispatch_x64_17_Skylake
    if (CPU_CAPABILITY_CURRENT.OK_17_Skylake){
        database.add<Test_FilterRgb32Euclidean>(
            "x64_AVX512", filter_rgb32_euclidean_x64_AVX512, to_blackwhite_rgb32_euclidean_x64_AVX512
        );
        database.add<Test_CompressRgb32Euclidean>("64x32_x64_AVX512", BinaryMatrixType::i64x32_x64_AVX512);
        database.add<Test_CompressRgb32Euclidean>("64x64_x64_AVX512", BinaryMatrixType::i64x64_x64_AVX512);
    }
#endif
#ifdef PA_AutoDispatch_arm64_13_NEON
    if (CPU_CAPABILITY_CURRENT.OK_13_NEON){
        database.add<Test_FilterRgb32Euclidean>(
            "arm64_NEON", filter_rgb32_euclidean_ARM64_NEON, to_blackwhite_rgb32_euclidean_ARM64_NEON
        );
        //  Pass the NEON compressor itself: on CPUs with UDOT, this matrix type dispatches to
        //  the DotProd level.
        database.add<Test_CompressRgb32Euclidean>(
            "64x8_arm64_NEON", BinaryMatrixType::arm64x8_x64_NEON,
            compress_rgb32_to_binary_euclidean_64x8_arm64_NEON
        );
    }
#endif
#ifdef PA_AutoDispatch_arm64_18_DotProd
    if (CPU_CAPABILITY_CURRENT.OK_18_DotProd){
        database.add<Test_FilterRgb32Euclidean>(
            "arm64_NEON_DotProd",
            filter_rgb32_euclidean_ARM64_NEON_DotProd, to_blackwhite_rgb32_euclidean_ARM64_NEON_DotProd
        );
        database.add<Test_CompressRgb32Euclidean>(
            "64x8_arm64_NEON_DotProd", BinaryMatrixType::arm64x8_x64_NEON,
            compress_rgb32_to_binary_euclidean_64x8_arm64_NEON_DotProd
        );
    }
#endif
}



}
}
