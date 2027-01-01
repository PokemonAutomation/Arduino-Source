/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <cstdlib>
#include "Common/Cpp/Color.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "PokemonChampions_BattleTextReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


ImageRGB32 white_text_to_black(
    const ImageViewRGB32& image, bool allow_yellow, int min_level, int max_level
){
    const int MAX_YELLOW_DIFFERENCE = 40;   //  Between red and green.
    ImageRGB32 ret(image.width(), image.height());
    for (size_t y = 0; y < image.height(); y++){
        for (size_t x = 0; x < image.width(); x++){
            const Color color(image.pixel(x, y));
            const int red = color.red();
            const int green = color.green();
            int level = std::min(red, green);
            if (!allow_yellow || std::abs(red - green) > MAX_YELLOW_DIFFERENCE){
                level = std::min(level, (int)color.blue());
            }
            const int text = std::clamp((level - min_level) * 255 / (max_level - min_level), 0, 255);
            const uint32_t value = 255 - text;
            ret.pixel(x, y) = 0xff000000 | value << 16 | value << 8 | value;
        }
    }
    return ret;
}


}
}
}
