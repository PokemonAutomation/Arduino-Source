/*  Kernels Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_Tests_H
#define PokemonAutomation_Kernels_Tests_H

#include "Common/Cpp/TestRunners/UnitTest.h"

namespace PokemonAutomation{
namespace Kernels{



void add_tests(UnitTestDatabase& database);

//  Add the benchmarks of the kernels, which only measure speed. They run with "--benchmark",
//  see Tests/CommandLineTests.h.
void add_benchmarks(UnitTestDatabase& database);



}
}
#endif