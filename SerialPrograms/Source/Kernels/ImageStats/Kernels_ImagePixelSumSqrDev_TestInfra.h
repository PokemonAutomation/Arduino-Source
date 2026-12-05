/*  Sum of Squares of Deviation Test Infra
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Compiler.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Kernels_ImagePixelSumSqrDev.h"

#ifndef PokemonAutomation_Kernels_ImagePixelSumSqrDev_TestInfra_H
#define PokemonAutomation_Kernels_ImagePixelSumSqrDev_TestInfra_H

namespace PokemonAutomation{
namespace Kernels{



using SumSqrDeviationConvert = void (*)(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);



//
//  Test widths from 0 to 1000, including widths that are and are not
//  divisible by the SIMD vector widths (4, 8, 16 pixels) so that both the
//  SIMD main loop and the partial-word tail are exercised.
//
constexpr size_t kTestWidths[] = {
    0,
    1, 2, 3,
    4, 5, 6, 7,
    8, 9, 10, 11, 12, 13,
    15, 16, 17, 18,
    23, 24, 31, 32, 33,
    40, 47, 48, 49, 56,
    63, 64, 65, 72, 80,
    95, 96, 97, 99, 100,
    112, 127, 128, 129, 131,
    144, 160, 191, 192, 193,
    200, 224, 255, 256, 257,
    288, 320, 352,
    383, 384, 385, 400,
    448, 480,
    511, 512, 513, 544,
    576, 607, 608, 640,
    672, 703, 704,
    736, 767, 768, 769,
    800, 832, 864,
    895, 896, 897, 928,
    959, 960, 991, 992,
    999, 1000,
};



//
//  Warning, this file is compiled in multiple ISA contexts.
//  We cannot define the functions here since they will be compiled differently.
//  If a higher (AVX512) version wins out in the linker, all versions will use
//  it and crash on older CPUs.
//
class Test_SumSqrDeviation : public UnitTest{
public:
    Test_SumSqrDeviation(
        const std::string& arch_str,
        SumSquareMode mode,
        size_t width, size_t height,
        SumSqrDeviationConvert convert
    );

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override;

private:
    SumSquareMode m_mode;
    size_t m_width;
    size_t m_height;
    SumSqrDeviationConvert m_convert;
};


//
//  The random pixels of `Test_SumSqrDeviation` never come near the limits of the kernels'
//  accumulators. This test compares opaque white against opaque black, so every pixel adds
//  the largest possible difference, 3 * 255^2. Use it with an image large enough to
//  overflow any accumulator that a kernel does not empty in time.
//
class Test_SumSqrDeviation_MaxDifference : public UnitTest{
public:
    Test_SumSqrDeviation_MaxDifference(
        const std::string& arch_str,
        SumSquareMode mode,
        size_t width, size_t height,
        SumSqrDeviationConvert convert
    );

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override;

private:
    size_t m_width;
    size_t m_height;
    SumSqrDeviationConvert m_convert;
};



}
}
#endif
