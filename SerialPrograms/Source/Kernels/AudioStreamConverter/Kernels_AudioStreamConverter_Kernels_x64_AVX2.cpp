/*  Audio Stream Converter (x64 AVX2)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef PA_AutoDispatch_x64_13_Haswell

#include <immintrin.h>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
//#include "Kernels/Kernels_x64_AVX2.h"
#include "Kernels_AudioStreamConverter_TestInfra.h"
#include "Kernels_AudioStreamConverter_Kernels_Default.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace Kernels{
namespace AudioStreamConverter{



PA_FORCE_INLINE __m256 convert_from_u8(__m256i x, float multiplier){
    const __m256 SCALE0 = _mm256_set1_ps(multiplier * (1.f / 128.f));
    const __m256 SCALE1 = _mm256_set1_ps(multiplier * -1.f);
    return _mm256_fmadd_ps(_mm256_cvtepi32_ps(x), SCALE0, SCALE1);
}
PA_FORCE_INLINE __m256i convert_to_u8(__m256 x, float multiplier){
    const __m256 SCALE = _mm256_set1_ps(multiplier);
    x = _mm256_mul_ps(x, SCALE);
    x = _mm256_min_ps(x, _mm256_set1_ps(127.0f / 128.0f));
    x = _mm256_max_ps(x, _mm256_set1_ps(-1.0f));
    x = _mm256_fmadd_ps(x, _mm256_set1_ps(128.f), _mm256_set1_ps(128.f));
    return _mm256_cvtps_epi32(x);
}
PA_FORCE_INLINE __m256 convert_from_s16(__m256i x, float multiplier){
    const __m256 SCALE = _mm256_set1_ps(multiplier * (1.0f / 32768.0f));
    return _mm256_mul_ps(_mm256_cvtepi32_ps(x), SCALE);
}
PA_FORCE_INLINE __m256i convert_to_s16(__m256 x, float multiplier){
    x = _mm256_mul_ps(x, _mm256_set1_ps(multiplier * 32768.f));
    x = _mm256_min_ps(x, _mm256_set1_ps(32767.f));
    x = _mm256_max_ps(x, _mm256_set1_ps(-32768.f));
    return _mm256_cvtps_epi32(x);
}
PA_FORCE_INLINE __m256 convert_from_s32(__m256i x, float multiplier){
    const __m256 SCALE = _mm256_set1_ps(multiplier * (1.0f / 2147483648.0f));
    return _mm256_mul_ps(_mm256_cvtepi32_ps(x), SCALE);
}
PA_FORCE_INLINE __m256i convert_to_s32(__m256 x, float multiplier){
    x = _mm256_mul_ps(x, _mm256_set1_ps(multiplier * 2147483648.f));
    x = _mm256_min_ps(x, _mm256_set1_ps(2147483520.f)); //  2^31 - 128
    x = _mm256_max_ps(x, _mm256_set1_ps(-2147483648.f));
    return _mm256_cvtps_epi32(x);
}



template <typename ExternalType>
void convert_from_x64_AVX2(r_ptr<float> native, c_ptr<ExternalType> ext, size_t samples, float multiplier);
template <typename ExternalType>
void convert_to_x64_AVX2(c_ptr<float> native, r_ptr<ExternalType> ext, size_t samples, float multiplier);



template <>
void convert_from_x64_AVX2<uint8_t>(r_ptr<float> native, c_ptr<uint8_t> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256i x = _mm256_cvtepu8_epi32(
            _mm_loadl_epi64((const __m128i*)ext)
        );
        _mm256_storeu_ps(native, convert_from_u8(x, multiplier));

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_from_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_to_x64_AVX2<uint8_t>(c_ptr<float> native, r_ptr<uint8_t> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256i x = convert_to_u8(_mm256_loadu_ps(native), multiplier);
        x = _mm256_shuffle_epi8(x, _mm256_setr_epi8(
            0, 4, 8, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 4, 8, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
        ));
        _mm_storeu_si32(
            (__m128i*)(ext + 0),
            _mm256_castsi256_si128(x)
        );
        _mm_storeu_si32(
            (__m128i*)(ext + 4),
            _mm256_extracti128_si256(x, 1)
        );

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_to_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_from_x64_AVX2<int16_t>(r_ptr<float> native, c_ptr<int16_t> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256i x = _mm256_cvtepi16_epi32(
            _mm_loadu_si128((const __m128i*)ext)
        );
        _mm256_storeu_ps(native, convert_from_s16(x, multiplier));

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_from_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_to_x64_AVX2<int16_t>(c_ptr<float> native, r_ptr<int16_t> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256i x = convert_to_s16(_mm256_loadu_ps(native), multiplier);
        x = _mm256_shuffle_epi8(x, _mm256_setr_epi8(
            0, 1, 4, 5, 8, 9, 12, 13, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 1, 4, 5, 8, 9, 12, 13, 0, 0, 0, 0, 0, 0, 0, 0
        ));
        _mm_storeu_si64(
            (__m128i*)(ext + 0),
            _mm256_castsi256_si128(x)
        );
        _mm_storeu_si64(
            (__m128i*)(ext + 4),
            _mm256_extracti128_si256(x, 1)
        );

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_to_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_from_x64_AVX2<int32_t>(r_ptr<float> native, c_ptr<int32_t> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256i x = _mm256_loadu_si256((const __m256i*)ext);
        _mm256_storeu_ps(native, convert_from_s32(x, multiplier));

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_from_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_to_x64_AVX2<int32_t>(c_ptr<float> native, r_ptr<int32_t> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256 x = _mm256_loadu_ps(native);
        _mm256_storeu_si256((__m256i*)ext, convert_to_s32(x, multiplier));

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_to_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_from_x64_AVX2<float>(r_ptr<float> native, c_ptr<float> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256 x = _mm256_loadu_ps(ext);
        x = _mm256_mul_ps(x, _mm256_set1_ps(multiplier));
        _mm256_storeu_ps(native, x);

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_from_Default(native, ext, samples, multiplier);
    }
}
template <>
void convert_to_x64_AVX2<float>(c_ptr<float> native, r_ptr<float> ext, size_t samples, float multiplier){
    while (samples >= 8){
        __m256 x = _mm256_loadu_ps(native);
        x = _mm256_mul_ps(x, _mm256_set1_ps(multiplier));
        _mm256_storeu_ps(ext, x);

        native += 8;
        ext += 8;
        samples -= 8;
    }
    if (samples > 0){
        convert_to_Default(native, ext, samples, multiplier);
    }
}







template <typename Type>
class Test_from_x64_AVX2 : public Test<Type>{
public:
    Test_from_x64_AVX2(size_t samples, float multiplier)
        : Test<Type>(
            "from_x64_AVX2",
            samples, multiplier,
            (ConvertFrom<Type>)convert_from_x64_AVX2<Type>,
            (ConvertTo<Type>)convert_to_Default<Type>
        )
    {}
};
template <typename Type>
class Test_to_x64_AVX2 : public Test<Type>{
public:
    Test_to_x64_AVX2(size_t samples, float multiplier)
        : Test<Type>(
            "to_x64_AVX2",
            samples, multiplier,
            (ConvertFrom<Type>)convert_from_Default<Type>,
            (ConvertTo<Type>)convert_to_x64_AVX2<Type>
        )
    {}
};
void add_tests_x64_AVX2(UnitTestDatabase& database){
    for (size_t samples = 2; samples < 1000; samples = (size_t)(samples * 1.1) + 1){
        for (float multiplier = 0.1f; multiplier <= 1.0f; multiplier += 0.1f){
            database.add<Test_from_x64_AVX2<uint8_t>>(samples, multiplier);
            database.add<Test_to_x64_AVX2<uint8_t>>(samples, multiplier);

            database.add<Test_from_x64_AVX2<int16_t>>(samples, multiplier);
            database.add<Test_to_x64_AVX2<int16_t>>(samples, multiplier);

            database.add<Test_from_x64_AVX2<int32_t>>(samples, multiplier);
            database.add<Test_to_x64_AVX2<int32_t>>(samples, multiplier);

            database.add<Test_from_x64_AVX2<float>>(samples, multiplier);
            database.add<Test_to_x64_AVX2<float>>(samples, multiplier);
        }
    }
}





}
}
}
#endif
