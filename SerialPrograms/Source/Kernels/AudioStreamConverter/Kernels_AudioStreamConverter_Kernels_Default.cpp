/*  Audio Stream Converter (Default)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels_AudioStreamConverter_TestInfra.h"

namespace PokemonAutomation{
namespace Kernels{
namespace AudioStreamConverter{



template <typename ExternalType>
void convert_from_Default(r_ptr<float> native, c_ptr<ExternalType> ext, size_t samples, float multiplier);
template <typename ExternalType>
void convert_to_Default(c_ptr<float> native, r_ptr<ExternalType> ext, size_t samples, float multiplier);
void add_tests_Default(UnitTestDatabase& database);



template <>
void convert_from_Default<uint8_t>(r_ptr<float> native, c_ptr<uint8_t> ext, size_t samples, float multiplier){
    const float SCALE = multiplier * (1.0f / 128.0f);
    for (size_t c = 0; c < samples; c++){
        native[c] = ((int)ext[c] - 128) * SCALE;
    }
}
template <>
void convert_to_Default<uint8_t>(c_ptr<float> native, r_ptr<uint8_t> ext, size_t samples, float multiplier){
    for (size_t c = 0; c < samples; c++){
        float x = native[c] * multiplier;
        x = std::clamp(x, -1.0f, 127.0f / 128.0f);
        x = x * 128.0f + 128.5f;
        ext[c] = (uint8_t)x;
    }
}
template <>
void convert_from_Default<int16_t>(r_ptr<float> native, c_ptr<int16_t> ext, size_t samples, float multiplier){
    const float SCALE = multiplier * (1.0f / 32768.0f);
    for (size_t c = 0; c < samples; c++){
        native[c] = (float)ext[c] * SCALE;
    }
}
template <>
void convert_to_Default<int16_t>(c_ptr<float> native, r_ptr<int16_t> ext, size_t samples, float multiplier){
    multiplier *= 32768.0f;
    for (size_t c = 0; c < samples; c++){
        float x = native[c] * multiplier;
        x = std::min(x, 32767.0f);
        x = std::max(x, -32768.0f);
        x += x > 0 ? 0.5f : -0.5f;
        ext[c] = (int16_t)x;
    }
}
template <>
void convert_from_Default<int32_t>(r_ptr<float> native, c_ptr<int32_t> ext, size_t samples, float multiplier){
    const float SCALE = multiplier * (1.0f / 2147483648.0f);
    for (size_t c = 0; c < samples; c++){
        native[c] = (float)ext[c] * SCALE;
    }
}
template <>
void convert_to_Default<int32_t>(c_ptr<float> native, r_ptr<int32_t> ext, size_t samples, float multiplier){
    constexpr float SCALE = 2147483648.0f;
    constexpr float MAX_SAFE = 2147483520.0f; //  2^31 - 128
    multiplier *= SCALE;
    for (size_t c = 0; c < samples; c++){
        float x = native[c] * multiplier;
        x = std::min(x, MAX_SAFE);
        x = std::max(x, -2147483648.0f);
        x += x > 0 ? 0.5f : -0.5f;
        ext[c] = (int32_t)x;
    }
}
template <>
void convert_from_Default<float>(r_ptr<float> native, c_ptr<float> ext, size_t samples, float multiplier){
    for (size_t c = 0; c < samples; c++){
        native[c] = ext[c] * multiplier;
    }
}
template <>
void convert_to_Default<float>(c_ptr<float> native, r_ptr<float> ext, size_t samples, float multiplier){
    for (size_t c = 0; c < samples; c++){
        ext[c] = native[c] * multiplier;
    }
}






template <typename Type>
class Test_Default : public Test<Type>{
public:
    Test_Default(size_t samples, float multiplier)
        : Test<Type>(
            "Default",
            samples, multiplier,
            (ConvertFrom<Type>)convert_from_Default<Type>,
            (ConvertTo<Type>)convert_to_Default<Type>
        )
    {}
};
void add_tests_Default(UnitTestDatabase& database){
    for (size_t samples = 2; samples < 1000; samples = (size_t)(samples * 1.1) + 1){
        for (float multiplier = 0.1f; multiplier <= 1.0f; multiplier += 0.1f){
            database.add<Test_Default<uint8_t>>(samples, multiplier);
            database.add<Test_Default<int16_t>>(samples, multiplier);
            database.add<Test_Default<int32_t>>(samples, multiplier);
            database.add<Test_Default<float>>(samples, multiplier);
        }
    }
}


}
}
}
