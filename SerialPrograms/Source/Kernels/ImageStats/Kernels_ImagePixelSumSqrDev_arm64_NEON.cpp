/*  Sum of Squares of Deviation (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The NEON level of `sum_sqr_deviation()`, and the tests of every arm64 version.
 *  The kernel is in Kernels_ImagePixelSumSqrDev_arm64_NEON.h.
 *
 */

#ifdef PA_AutoDispatch_arm64_13_NEON

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels_ImagePixelSumSqrDev_arm64_NEON.h"
#include "Kernels_ImagePixelSumSqrDev_TestInfra.h"

namespace PokemonAutomation{
namespace Kernels{


//  The version that `sum_sqr_deviation()` dispatches to.
template <SumSquareMode mode>
void sum_sqr_deviation_arm64_NEON(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
){
    sum_sqr_deviation_arm64_NEON<mode, false>(
        count, sumsqrs,
        width, height,
        ref, ref_bytes_per_line,
        img, img_bytes_per_line,
        background
    );
}


template
void sum_sqr_deviation_arm64_NEON<SumSquareMode::REFERENCE_ALPHA>(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);
template
void sum_sqr_deviation_arm64_NEON<SumSquareMode::USE_BACKGROUND>(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);
template
void sum_sqr_deviation_arm64_NEON<SumSquareMode::ARBITRATE_ALPHAS>(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);


#ifdef PA_AutoDispatch_arm64_18_DotProd
//  The version for the DotProd level, in
//  Kernels_ImagePixelSumSqrDev_arm64_NEON_DotProd.cpp.
template <SumSquareMode mode>
void sum_sqr_deviation_arm64_NEON_DotProd(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);
#endif


class Test_SumSqrDeviation_arm64_NEON : public Test_SumSqrDeviation{
public:
    Test_SumSqrDeviation_arm64_NEON(
        const std::string& arch_str,
        SumSquareMode mode,
        size_t width, size_t height,
        SumSqrDeviationConvert convert
    )
        : Test_SumSqrDeviation(
            arch_str,
            mode,
            width, height,
            convert
        )
    {}
};


//  Add the tests of one arm64 version of the kernel, given its function for each mode.
void add_tests_sum_sqr_deviation_arm64_NEON(
    UnitTestDatabase& database, const std::string& arch_str,
    SumSqrDeviationConvert reference_alpha,
    SumSqrDeviationConvert use_background,
    SumSqrDeviationConvert arbitrate_alphas
){
    auto add_all_modes = [&](size_t width, size_t height){
        database.add<Test_SumSqrDeviation_arm64_NEON>(
            arch_str, SumSquareMode::REFERENCE_ALPHA, width, height, reference_alpha
        );
        database.add<Test_SumSqrDeviation_arm64_NEON>(
            arch_str, SumSquareMode::USE_BACKGROUND, width, height, use_background
        );
        database.add<Test_SumSqrDeviation_arm64_NEON>(
            arch_str, SumSquareMode::ARBITRATE_ALPHAS, width, height, arbitrate_alphas
        );
    };
    for (size_t width : kTestWidths){
        add_all_modes(width, (width % 5) + 1);
    }
    add_all_modes(0, 0);
    add_all_modes(64, 0);

    //  The running sums are added to the outputs every 16512 blocks of 16 pixels. 1000
    //  pixels per row is 63 blocks, so 600 rows are 37800 blocks: two flushes in the image.
    database.add<Test_SumSqrDeviation_MaxDifference>(
        arch_str, SumSquareMode::REFERENCE_ALPHA, 1000, 600, reference_alpha
    );
    database.add<Test_SumSqrDeviation_MaxDifference>(
        arch_str, SumSquareMode::USE_BACKGROUND, 1000, 600, use_background
    );
    database.add<Test_SumSqrDeviation_MaxDifference>(
        arch_str, SumSquareMode::ARBITRATE_ALPHAS, 1000, 600, arbitrate_alphas
    );
}
void add_tests_sum_sqr_deviation_arm64_NEON(UnitTestDatabase& database){
    add_tests_sum_sqr_deviation_arm64_NEON(
        database, "arm64_NEON",
        sum_sqr_deviation_arm64_NEON<SumSquareMode::REFERENCE_ALPHA>,
        sum_sqr_deviation_arm64_NEON<SumSquareMode::USE_BACKGROUND>,
        sum_sqr_deviation_arm64_NEON<SumSquareMode::ARBITRATE_ALPHAS>
    );
}
#ifdef PA_AutoDispatch_arm64_18_DotProd
//  The DotProd level. The kernel is in
//  Kernels_ImagePixelSumSqrDev_arm64_NEON_DotProd.cpp, built with UDOT on. The tests are
//  here, because that file must build nothing but the kernel.
void add_tests_sum_sqr_deviation_arm64_NEON_DotProd(UnitTestDatabase& database){
    add_tests_sum_sqr_deviation_arm64_NEON(
        database, "arm64_NEON_DotProd",
        sum_sqr_deviation_arm64_NEON_DotProd<SumSquareMode::REFERENCE_ALPHA>,
        sum_sqr_deviation_arm64_NEON_DotProd<SumSquareMode::USE_BACKGROUND>,
        sum_sqr_deviation_arm64_NEON_DotProd<SumSquareMode::ARBITRATE_ALPHAS>
    );
}
#endif




}
}
#endif
