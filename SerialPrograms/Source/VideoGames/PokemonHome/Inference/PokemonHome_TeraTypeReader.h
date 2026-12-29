/*  Tera Type Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_TeraTypeReader_H
#define PokemonAutomation_PokemonHome_TeraTypeReader_H

#include <map>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "Pokemon/Pokemon_Types.h"

namespace PokemonAutomation {
namespace NintendoSwitch {
namespace PokemonHome {

//  Find all tera type symbols inside the image.
std::multimap<double, std::pair<Pokemon::PokemonTeraType, ImagePixelBox>> find_tera_type_symbols(
    const ImageViewPlanar32& original_screen,
    const ImageViewRGB32& image,
    double max_area_ratio
);

//  Reads the tera type of a Pokemon.
Pokemon::PokemonTeraType read_pokemon_tera_type(
    const ImageViewRGB32& original_screen,
    const ImageFloatBox& box = ImageFloatBox(0.463, 0.09, 0.04, 0.06)
);

void add_tests_TeraTypeReader(UnitTestDatabase& database);

}
}
}

#endif
