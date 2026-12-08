/*  Waterfill Core (arm64 NEON with UDOT)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Various waterfill functions using NEON kernels instantiated with DotProd support.
 *  The krenel template is in Kernels_Waterfill_Core_64x8_arm64_NEON.h.
 *
 */

#ifdef PA_AutoDispatch_arm64_18_DotProd

#include "Kernels_Waterfill_Routines.h"
#include "Kernels_Waterfill_Core_64x8_arm64_NEON.h"

namespace PokemonAutomation{
namespace Kernels{
namespace Waterfill{


//  `Waterfill_64x8_arm64_NEON` with UDOT in `popcount_sumcoord()`. It needs its own name:
//  the waterfill templates built from `Waterfill_64x8_arm64_NEON` here would have the same
//  names as the NEON level's copies without UDOT, and the linker would keep only one of them.
struct Waterfill_64x8_arm64_NEON_DotProd : public Waterfill_64x8_arm64_NEON{
    static PA_FORCE_INLINE uint64_t popcount_sumcoord(
        uint64_t& sum_xcoord, uint64_t& sum_ycoord,
        const BinaryTile_64x8_arm64_NEON& tile
    ){
        return popcount_sumcoord_arm64_NEON<true>(sum_xcoord, sum_ycoord, tile);
    }
};


std::vector<WaterfillObject> find_objects_inplace_64x8_arm64_NEON_DotProd(PackedBinaryMatrix_IB& matrix, size_t min_area){
    return find_objects_inplace<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_arm64_NEON_DotProd>(
        static_cast<PackedBinaryMatrix_64x8_arm64_NEON&>(matrix).get(),
        min_area
    );
}
std::unique_ptr<WaterfillSession> make_WaterfillSession_64x8_arm64_NEON_DotProd(PackedBinaryMatrix_IB* matrix){
    return matrix == nullptr
        ? std::make_unique<WaterfillSession_t<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_arm64_NEON_DotProd>>()
        : std::make_unique<WaterfillSession_t<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_arm64_NEON_DotProd>>(
            static_cast<PackedBinaryMatrix_64x8_arm64_NEON*>(matrix)->get()
        );
}

//  `Waterfill_64x8_arm64_NEON_DotProd::popcount_sumcoord()`, for its unit test.
uint64_t popcount_sumcoord_64x8_arm64_NEON_DotProd(
    uint64_t& sum_xcoord, uint64_t& sum_ycoord,
    const BinaryTile_64x8_arm64_NEON& tile
){
    return Waterfill_64x8_arm64_NEON_DotProd::popcount_sumcoord(sum_xcoord, sum_ycoord, tile);
}



}
}
}
#endif
