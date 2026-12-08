/*  YUV Conversion Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_YUVConversion_Tests_H
#define PokemonAutomation_Kernels_YUVConversion_Tests_H

#include "Common/Cpp/TestRunners/UnitTest.h"

namespace PokemonAutomation{
namespace Kernels{



//  Add a test for each YUV layout and each implementation of the YUV to RGB kernels
//  that this build has and this CPU supports, including Default.
void add_tests_YUVConversion(UnitTestDatabase& database);



}
}
#endif
