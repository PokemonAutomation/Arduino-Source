/*  Binary Image Basic Filters (arm64 NEON with UDOT)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Kernels implemented with UDOT in NEON.
 *
 */

#ifdef PA_AutoDispatch_arm64_18_DotProd

#include "Kernels/BinaryMatrix/Kernels_BinaryMatrix_Arch_64x8_arm64_NEON.h"
#include "Kernels_BinaryImage_BasicFilters_Routines.h"
#include "Kernels_BinaryImage_BasicFilters_arm64_NEON.h"


namespace PokemonAutomation{
namespace Kernels{


void compress_rgb32_to_binary_euclidean_64x8_arm64_NEON_DotProd(
    const uint32_t* image, size_t bytes_per_row,
    PackedBinaryMatrix_IB& matrix,
    uint32_t expected, double max_euclidean_distance
){
    Compressor_RgbEuclidean_arm64_NEON<true> compressor(expected, max_euclidean_distance);
    compress_rgb32_to_binary(
        image, bytes_per_row,
        static_cast<PackedBinaryMatrix_64x8_arm64_NEON&>(matrix).get(), compressor
    );
}



}
}
#endif
