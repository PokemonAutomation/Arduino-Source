/*  YUV Conversion Benchmarks
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_YUVConversion_Benchmark_H
#define PokemonAutomation_Kernels_YUVConversion_Benchmark_H

#include "Common/Cpp/TestRunners/UnitTest.h"

namespace PokemonAutomation{
namespace Kernels{



//  Add a benchmark for each YUV layout `frame_to_ImageRGB32()` supports, each
//  implementation of the YUV to RGB kernels that this build has and this CPU supports,
//  and Qt's own `QVideoFrame::toImage()` as the baseline. Each benchmark always passes:
//  it logs how long it takes to convert a single 3840x2160 frame, on one thread.
//  Called by `Kernels::add_benchmarks()`.
void add_benchmarks_YUVConversion(UnitTestDatabase& database);



}
}
#endif