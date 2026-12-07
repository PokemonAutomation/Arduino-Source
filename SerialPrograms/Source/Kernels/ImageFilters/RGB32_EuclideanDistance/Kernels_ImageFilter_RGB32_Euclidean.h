/*  Image Filters RGB32 Euclidean Distance
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Perform a filter over an image and replace pixels that match the filter.
 *
 */

#ifndef PokemonAutomation_Kernels_ImageFilter_RGB32_Euclidean_H
#define PokemonAutomation_Kernels_ImageFilter_RGB32_Euclidean_H

#include <stdint.h>
#include <cstddef>

namespace PokemonAutomation{
namespace Kernels{



size_t filter_rgb32_euclidean(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    uint32_t replacement, bool replace_color_within_range,
    uint32_t expected, double max_euclidean_distance
);

//  Given an image, write a black and white copy of it to `out`, and return the number of
//  pixels whose color is within `max_euclidean_distance` of the color `expected` (alpha is
//  ignored). If `in_range_black` is true, those pixels become black and the others white;
//  if false, the other way around. Run the fastest kernel this CPU and the processor level
//  allow. Throws InternalProgramError if the image has more than 2^32 pixels.
size_t to_blackwhite_rgb32_euclidean(
    const uint32_t* in, size_t in_bytes_per_row, size_t width, size_t height,
    uint32_t* out, size_t out_bytes_per_row,
    bool in_range_black,
    uint32_t expected, double max_euclidean_distance
);




}
}
#endif
