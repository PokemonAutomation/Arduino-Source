/*  Box Gender Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "PokemonSV_BoxGenderDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonSV{

BoxGenderDetector::BoxGenderDetector(Color color)
    : Pokemon::BoxGenderDetector({0.965, 0.019, 0.019, 0.034}, 0.2, color)
{}


}
}
}

