/*  Sum of Squares of Deviation (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  How this kernel gets its speed:
 *  - It loads 16 pixels of each image with plain loads, as four uint32x4 vectors of
 *    BGRA pixels. Loads that split the channels apart (`vld4q_u8()`) are about twice as
 *    slow on Apple cores.
 *  - It gathers the 16 alpha bytes into one vector to find the opaque pixels with one
 *    compare, then a table lookup turns those flags into a byte mask for each vector.
 *  - It computes |ref - img| of every byte, zeroes the bytes that must not count with
 *    the mask, then squares and adds the 4 bytes of each pixel with one dot-product
 *    instruction (UDOT, `vdotq_u32()`).
 *  - It keeps the per-lane sums across rows and adds them to the 64-bit outputs only
 *    before they could overflow.
 *  - It finishes a row whose width is not a multiple of 16 with one more 16-pixel block
 *    that ends at the end of the row, with the pixels already counted masked out.
 *
 */

#ifdef PA_AutoDispatch_arm64_13_NEON

#include <arm_neon.h>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels_ImagePixelSumSqrDev.h"
#include "Kernels_ImagePixelSumSqrDev_TestInfra.h"

namespace PokemonAutomation{
namespace Kernels{


template <SumSquareMode mode>
void sum_sqr_deviation_Default(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
);



//  UDOT (`vdotq_u32()`) needs the dot-product extension of ARMv8.2. Every Apple Silicon
//  CPU has it, and compilers enable it when building for macOS. Builds without it (e.g.
//  GCC for generic arm64 Linux) use the slower fallback in `dot_accumulate_arm64_NEON()`.
#ifdef __ARM_FEATURE_DOTPROD
constexpr bool SUM_SQR_DEVIATION_DOTPROD = true;
#else
constexpr bool SUM_SQR_DEVIATION_DOTPROD = false;
#endif


//  Multiply the bytes of `a` and `b` and add the products into the uint32 lanes of `acc`.
//  With UDOT, each lane gets the 4 products of its own 4 bytes, i.e. one pixel.
//  The fallback multiplies into 16 bits (u8 * u8 -> u16, so 255^2 fits) and adds pairs of
//  neighboring products into the lanes. The products land in different lanes, but the
//  total over all lanes is the same, which is all this kernel uses. Either way, a lane
//  gets at most 4 products per call.
template <bool DOTPROD>
PA_FORCE_INLINE uint32x4_t dot_accumulate_arm64_NEON(uint32x4_t acc, uint8x16_t a, uint8x16_t b){
#ifdef __ARM_FEATURE_DOTPROD
    if (DOTPROD){
        return vdotq_u32(acc, a, b);
    }
#endif
    acc = vpadalq_u16(acc, vmull_u8(vget_low_u8(a), vget_low_u8(b)));
    return vpadalq_u16(acc, vmull_high_u8(a, b));
}


//  Return 0xff for each of the 16 pixels in `p0`-`p3` that is opaque (alpha >= 128),
//  else 0. Byte j of the result is pixel j: `p0` holds pixels 0-3, `p1` pixels 4-7, etc.
//  The alpha byte is the high byte of each pixel. Unzipping the odd 16-bit halves keeps
//  red + alpha, and unzipping their odd bytes keeps alpha.
PA_FORCE_INLINE uint8x16_t opaque_flags_arm64_NEON(
    uint32x4_t p0, uint32x4_t p1, uint32x4_t p2, uint32x4_t p3
){
    uint16x8_t ra0 = vuzp2q_u16(vreinterpretq_u16_u32(p0), vreinterpretq_u16_u32(p1));
    uint16x8_t ra1 = vuzp2q_u16(vreinterpretq_u16_u32(p2), vreinterpretq_u16_u32(p3));
    uint8x16_t alpha = vuzp2q_u8(vreinterpretq_u8_u16(ra0), vreinterpretq_u8_u16(ra1));
    return vcltzq_s8(vreinterpretq_s8_u8(alpha));
}


//  `vqtbl1q_u8(flags, EXPAND_TO_COLOR_arm64_NEON[k])` turns the 16 per-pixel flags from
//  `opaque_flags_arm64_NEON()` into a byte mask for the 4 pixels of vector k: each pixel's
//  flag on its B, G and R bytes, and 0 on its alpha byte (an index >= 16 gives 0).
alignas(16) static const uint8_t EXPAND_TO_COLOR_arm64_NEON[4][16] = {
    { 0,  0,  0, 255,   1,  1,  1, 255,   2,  2,  2, 255,   3,  3,  3, 255},
    { 4,  4,  4, 255,   5,  5,  5, 255,   6,  6,  6, 255,   7,  7,  7, 255},
    { 8,  8,  8, 255,   9,  9,  9, 255,  10, 10, 10, 255,  11, 11, 11, 255},
    {12, 12, 12, 255,  13, 13, 13, 255,  14, 14, 14, 255,  15, 15, 15, 255},
};


//  Values that stay the same for a whole image.
struct SumSqrDeviationConstants_arm64_NEON{
    uint8x16_t expand_to_color[4];  //  EXPAND_TO_COLOR_arm64_NEON, loaded
    uint8x16_t ones;                //  1 in every byte, to count flags with a dot product
    uint8x16_t colors;              //  0xff on the B, G and R bytes of every pixel
    uint8x16_t background;          //  the background pixel, 4 times

    //  The last block of a row ends at the end of the row, so it overlaps the block before.
    //  These masks keep only its pixels that were not counted yet.
    uint8x16_t tail_pixels;         //  0xff per pixel, as from `opaque_flags_arm64_NEON()`
    uint8x16_t tail_colors[4];      //  `colors` of those pixels, per vector

    SumSqrDeviationConstants_arm64_NEON(size_t width, uint32_t background_pixel){
        for (int k = 0; k < 4; k++){
            expand_to_color[k] = vld1q_u8(EXPAND_TO_COLOR_arm64_NEON[k]);
        }
        ones = vdupq_n_u8(1);
        colors = vreinterpretq_u8_u32(vdupq_n_u32(0x00ffffff));
        background = vreinterpretq_u8_u32(vdupq_n_u32(background_pixel));

        //  e.g. width = 37: the last block covers pixels 21-36 of the row, and pixels
        //  21-31 were already counted, so only its last 37 % 16 = 5 pixels count.
        alignas(16) static const uint8_t IOTA[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
        size_t new_pixels = width % 16;
        tail_pixels = vcgeq_u8(vld1q_u8(IOTA), vdupq_n_u8((uint8_t)(16 - new_pixels)));
        for (int k = 0; k < 4; k++){
            tail_colors[k] = vqtbl1q_u8(tail_pixels, expand_to_color[k]);
        }
    }
};


//  Per-lane running sums. They are kept across rows, and `flush()` adds them to the
//  64-bit outputs before any lane could overflow.
struct SumSqrDeviationSums_arm64_NEON{
    uint32x4_t squares[4];      //  squared differences, one accumulator per 4-pixel vector
    uint32x4_t count255;        //  255 * (number of opaque "ref" pixels)
    uint32x4_t only_one255;     //  255 * (number of pixels opaque in only one image)

    SumSqrDeviationSums_arm64_NEON(){
        clear();
    }
    void clear(){
        for (int k = 0; k < 4; k++){
            squares[k] = vdupq_n_u32(0);
        }
        count255 = vdupq_n_u32(0);
        only_one255 = vdupq_n_u32(0);
    }
    void flush(uint64_t& count, uint64_t& sumsqrs){
        uint64_t total = 0;
        for (int k = 0; k < 4; k++){
            total += vaddlvq_u32(squares[k]);
        }
        //  `SumSquareMode::ARBITRATE_ALPHAS` counts a pixel that is opaque in only one
        //  image as the maximum difference, 255 on each of B, G and R.
        total += vaddlvq_u32(only_one255) / 255 * (3 * 255 * 255);
        sumsqrs += total;
        count += vaddlvq_u32(count255) / 255;
        clear();
    }
};


//  Add 16 pixels of "ref" and "img" to `sums`. `TAIL` is for the last block of a row,
//  which only counts its pixels in `constants.tail_pixels`.
template <SumSquareMode mode, bool DOTPROD, bool TAIL>
PA_FORCE_INLINE void sum_sqr_deviation_arm64_NEON_16px(
    SumSqrDeviationSums_arm64_NEON& sums,
    const SumSqrDeviationConstants_arm64_NEON& constants,
    const uint32_t* ref, const uint32_t* img
){
    uint32x4_t r[4];
    uint32x4_t i[4];
    for (int k = 0; k < 4; k++){
        r[k] = vld1q_u32(ref + 4*k);
        i[k] = vld1q_u32(img + 4*k);
    }

    uint8x16_t opaque_ref = opaque_flags_arm64_NEON(r[0], r[1], r[2], r[3]);
    if (TAIL){
        opaque_ref = vandq_u8(opaque_ref, constants.tail_pixels);
    }
    sums.count255 = dot_accumulate_arm64_NEON<DOTPROD>(sums.count255, opaque_ref, constants.ones);

    //  0xff for each pixel whose color differences count.
    uint8x16_t keep = opaque_ref;
    if (mode == SumSquareMode::ARBITRATE_ALPHAS){
        uint8x16_t opaque_img = opaque_flags_arm64_NEON(i[0], i[1], i[2], i[3]);
        if (TAIL){
            opaque_img = vandq_u8(opaque_img, constants.tail_pixels);
        }
        //  Count the differences where both pixels are opaque. A pixel that is opaque in
        //  only one image always adds 3 * 255^2, so just count those pixels.
        keep = vandq_u8(opaque_ref, opaque_img);
        sums.only_one255 = dot_accumulate_arm64_NEON<DOTPROD>(
            sums.only_one255, veorq_u8(opaque_ref, opaque_img), constants.ones
        );
    }

    for (int k = 0; k < 4; k++){
        //  The flags of the 4 pixels of vector k, on their B, G and R bytes.
        uint8x16_t mask = vqtbl1q_u8(keep, constants.expand_to_color[k]);
        uint8x16_t d;
        if (mode == SumSquareMode::USE_BACKGROUND){
            //  Transparent "ref" pixels are replaced by the background. Then clear the alpha
            //  bytes, and in the last block also the pixels already counted.
            uint8x16_t rb = vbslq_u8(mask, vreinterpretq_u8_u32(r[k]), constants.background);
            d = vabdq_u8(rb, vreinterpretq_u8_u32(i[k]));
            d = vandq_u8(d, TAIL ? constants.tail_colors[k] : constants.colors);
        }else{
            d = vabdq_u8(vreinterpretq_u8_u32(r[k]), vreinterpretq_u8_u32(i[k]));
            d = vandq_u8(d, mask);
        }
        sums.squares[k] = dot_accumulate_arm64_NEON<DOTPROD>(sums.squares[k], d, d);
    }
}


template <SumSquareMode mode, bool DOTPROD>
void sum_sqr_deviation_arm64_NEON(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
){
    //  The last block of a row starts 16 pixels before its end, so rows need 16 pixels.
    if (width < 16){
        sum_sqr_deviation_Default<mode>(
            count, sumsqrs,
            width, height,
            ref, ref_bytes_per_line,
            img, img_bytes_per_line,
            background
        );
        return;
    }
    if (width > 22017){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Width limit exceeded: " + std::to_string(width));
    }

    const SumSqrDeviationConstants_arm64_NEON constants(width, background);
    const size_t full_blocks = width / 16;
    const size_t tail_offset = 16 - width % 16;     //  how far the last block steps back
    const size_t blocks_per_row = full_blocks + (width % 16 != 0);

    //  Each block adds at most 4 products of up to 255^2 to a lane of `squares`, so flush
    //  the sums before 2^32 / (4 * 255^2) = 16512 blocks. The other lanes grow slower.
    const size_t MAX_BLOCKS = 16512;
    size_t blocks = 0;

    SumSqrDeviationSums_arm64_NEON sums;
    for (size_t row = 0; row < height; row++){
        if (blocks + blocks_per_row > MAX_BLOCKS){
            sums.flush(count, sumsqrs);
            blocks = 0;
        }
        blocks += blocks_per_row;

        const uint32_t* r = ref;
        const uint32_t* i = img;
        size_t lc = full_blocks;
        do{
            sum_sqr_deviation_arm64_NEON_16px<mode, DOTPROD, false>(sums, constants, r, i);
            r += 16;
            i += 16;
        }while (--lc);
        if (width % 16){
            sum_sqr_deviation_arm64_NEON_16px<mode, DOTPROD, true>(
                sums, constants, r - tail_offset, i - tail_offset
            );
        }

        ref = (const uint32_t*)((const char*)ref + ref_bytes_per_line);
        img = (const uint32_t*)((const char*)img + img_bytes_per_line);
    }
    sums.flush(count, sumsqrs);
}


//  The version that `sum_sqr_deviation()` dispatches to.
template <SumSquareMode mode>
void sum_sqr_deviation_arm64_NEON(
    uint64_t& count, uint64_t& sumsqrs,
    size_t width, size_t height,
    const uint32_t* ref, size_t ref_bytes_per_line,
    const uint32_t* img, size_t img_bytes_per_line,
    uint32_t background
){
    sum_sqr_deviation_arm64_NEON<mode, SUM_SQR_DEVIATION_DOTPROD>(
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


template <bool DOTPROD>
void add_tests_sum_sqr_deviation_arm64_NEON(UnitTestDatabase& database, const std::string& arch_str){
    auto add_all_modes = [&](size_t width, size_t height){
        database.add<Test_SumSqrDeviation_arm64_NEON>(
            arch_str, SumSquareMode::REFERENCE_ALPHA, width, height,
            (SumSqrDeviationConvert)sum_sqr_deviation_arm64_NEON<SumSquareMode::REFERENCE_ALPHA, DOTPROD>
        );
        database.add<Test_SumSqrDeviation_arm64_NEON>(
            arch_str, SumSquareMode::USE_BACKGROUND, width, height,
            (SumSqrDeviationConvert)sum_sqr_deviation_arm64_NEON<SumSquareMode::USE_BACKGROUND, DOTPROD>
        );
        database.add<Test_SumSqrDeviation_arm64_NEON>(
            arch_str, SumSquareMode::ARBITRATE_ALPHAS, width, height,
            (SumSqrDeviationConvert)sum_sqr_deviation_arm64_NEON<SumSquareMode::ARBITRATE_ALPHAS, DOTPROD>
        );
    };
    for (size_t width : kTestWidths){
        add_all_modes(width, (width % 5) + 1);
    }
    add_all_modes(0, 0);
    add_all_modes(64, 0);

    //  The running sums are added to the outputs every 16512 blocks of 16 pixels. 1000
    //  pixels per row is 63 blocks, so 600 rows are 37800 blocks: two flushes in the image.
    auto add_max_difference = [&](SumSquareMode mode, SumSqrDeviationConvert convert){
        database.add<Test_SumSqrDeviation_MaxDifference>(arch_str, mode, 1000, 600, convert);
    };
    add_max_difference(
        SumSquareMode::REFERENCE_ALPHA,
        (SumSqrDeviationConvert)sum_sqr_deviation_arm64_NEON<SumSquareMode::REFERENCE_ALPHA, DOTPROD>
    );
    add_max_difference(
        SumSquareMode::USE_BACKGROUND,
        (SumSqrDeviationConvert)sum_sqr_deviation_arm64_NEON<SumSquareMode::USE_BACKGROUND, DOTPROD>
    );
    add_max_difference(
        SumSquareMode::ARBITRATE_ALPHAS,
        (SumSqrDeviationConvert)sum_sqr_deviation_arm64_NEON<SumSquareMode::ARBITRATE_ALPHAS, DOTPROD>
    );
}
void add_tests_sum_sqr_deviation_arm64_NEON(UnitTestDatabase& database){
    add_tests_sum_sqr_deviation_arm64_NEON<SUM_SQR_DEVIATION_DOTPROD>(database, "arm64_NEON");
#ifdef __ARM_FEATURE_DOTPROD
    //  Also test the fallback for CPUs without UDOT, which no Mac would run otherwise.
    add_tests_sum_sqr_deviation_arm64_NEON<false>(database, "arm64_NEON_NoDotProd");
#endif
}




}
}
#endif
