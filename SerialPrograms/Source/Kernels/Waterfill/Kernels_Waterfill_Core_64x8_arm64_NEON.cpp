/*  Waterfill Core (arm64 NEON)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef PA_AutoDispatch_arm64_13_NEON

// #define USE_CPP_TEMPLATE_IMPL

#include "Kernels_Waterfill_Routines.h"
#include <cstdio>
#include <random>
#include <string>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels_Waterfill_Core_64x8_arm64_NEON.h"

#ifdef USE_CPP_TEMPLATE_IMPL
#include "Kernels_Waterfill_Core_64xH_Default.h"
#endif

namespace PokemonAutomation{
namespace Kernels{
namespace Waterfill{

#ifdef USE_CPP_TEMPLATE_IMPL

using Waterfill_64x8_Default = Waterfill_64xH_Default<BinaryTile_64x8_arm64_NEON>;

std::vector<WaterfillObject> find_objects_inplace_64x8_arm64_NEON(PackedBinaryMatrix_IB& matrix, size_t min_area){
    return find_objects_inplace<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_Default>(
        static_cast<PackedBinaryMatrix_64x8_arm64_NEON&>(matrix).get(),
        min_area
    );
}
std::unique_ptr<WaterfillSession> make_WaterfillSession_64x8_arm64_NEON(PackedBinaryMatrix_IB* matrix){
    return matrix == nullptr
        ? std::make_unique<WaterfillSession_t<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_Default>>()
        : std::make_unique<WaterfillSession_t<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_Default>>(
            static_cast<PackedBinaryMatrix_64x8_arm64_NEON*>(matrix)->get()
        );
}

#else

std::vector<WaterfillObject> find_objects_inplace_64x8_arm64_NEON(PackedBinaryMatrix_IB& matrix, size_t min_area){
    return find_objects_inplace<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_arm64_NEON>(
        static_cast<PackedBinaryMatrix_64x8_arm64_NEON&>(matrix).get(),
        min_area
    );
}
std::unique_ptr<WaterfillSession> make_WaterfillSession_64x8_arm64_NEON(PackedBinaryMatrix_IB* matrix){
    return matrix == nullptr
        ? std::make_unique<WaterfillSession_t<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_arm64_NEON>>()
        : std::make_unique<WaterfillSession_t<BinaryTile_64x8_arm64_NEON, Waterfill_64x8_arm64_NEON>>(
            static_cast<PackedBinaryMatrix_64x8_arm64_NEON*>(matrix)->get()
        );
}

#endif



//  Check `popcount_sumcoord()` of `Routines`, a version of `Waterfill_64x8_arm64_NEON`,
//  against a bit-by-bit count. The waterfill tests on images only reach the tiles that
//  real objects make. These tiles cover every case:
//    - the empty and the full tile, which has the largest count and sums,
//    - every single bit,
//    - every byte value at every byte position, which uses every entry of the nibble
//      position tables with every x and y weight,
//  - random tiles with 1/8, 1/2 and 7/8 of their bits set.
template <typename Routines>
class Test_Waterfill_TileSums_64x8_arm64_NEON : public UnitTest{
public:
    Test_Waterfill_TileSums_64x8_arm64_NEON(const std::string& arch_str)
        : UnitTest("Kernels::Waterfill - " + arch_str + " - popcount_sumcoord")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::vector<BinaryTile_64x8_arm64_NEON> tiles;
        BinaryTile_64x8_arm64_NEON tile;
        tile.set_zero();
        tiles.push_back(tile);
        tile.set_ones();
        tiles.push_back(tile);
        for (size_t y = 0; y < 8; y++){
            for (size_t x = 0; x < 64; x++){
                tile.set_zero();
                tile.set_bit(x, y);
                tiles.push_back(tile);
            }
        }
        for (size_t y = 0; y < 8; y++){
            for (size_t byte = 0; byte < 8; byte++){
                for (uint64_t value = 1; value < 256; value++){
                    tile.set_zero();
                    tile.row(y) = value << (8 * byte);
                    tiles.push_back(tile);
                }
            }
        }
        std::mt19937_64 generator(1);
        for (size_t c = 0; c < 3000; c++){
            for (size_t y = 0; y < 8; y++){
                uint64_t bits = generator();
                if (c % 3 == 0){
                    bits &= generator() & generator();
                }else if (c % 3 == 2){
                    bits |= generator() | generator();
                }
                tile.row(y) = bits;
            }
            tiles.push_back(tile);
        }

        scope.throw_if_cancelled();
        for (const BinaryTile_64x8_arm64_NEON& t : tiles){
            std::string error = check(t);
            if (!error.empty()){
                return error;
            }
        }
        return true;
    }

private:
    //  Return "" if `popcount_sumcoord()` is right on `tile`, else what went wrong.
    static std::string check(const BinaryTile_64x8_arm64_NEON& tile){
        uint64_t expected_count = 0;
        uint64_t expected_x = 0;
        uint64_t expected_y = 0;
        for (size_t y = 0; y < 8; y++){
            for (size_t x = 0; x < 64; x++){
                if (tile.get_bit(x, y)){
                    expected_count++;
                    expected_x += x;
                    expected_y += y;
                }
            }
        }
        uint64_t sum_x = 0;
        uint64_t sum_y = 0;
        uint64_t count = Routines::popcount_sumcoord(sum_x, sum_y, tile);
        if (count == expected_count && sum_x == expected_x && sum_y == expected_y){
            return "";
        }
        std::string message = "tile rows";
        for (size_t y = 0; y < 8; y++){
            char buffer[24];
            std::snprintf(buffer, sizeof(buffer), " 0x%016llx", (unsigned long long)tile.row(y));
            message += buffer;
        }
        return message +
            ": got count " + std::to_string(count) +
            ", sum_x " + std::to_string(sum_x) + ", sum_y " + std::to_string(sum_y) +
            "; expected " + std::to_string(expected_count) +
            ", " + std::to_string(expected_x) + ", " + std::to_string(expected_y);
    }
};

#ifdef PA_AutoDispatch_arm64_18_DotProd
//  `popcount_sumcoord()` of the DotProd level, in
//  Kernels_Waterfill_Core_64x8_arm64_NEON_DotProd.cpp, as a `Routines` for the test above.
//  That file is built with UDOT on, so it must build nothing but the waterfill.
uint64_t popcount_sumcoord_64x8_arm64_NEON_DotProd(
    uint64_t& sum_xcoord, uint64_t& sum_ycoord,
    const BinaryTile_64x8_arm64_NEON& tile
);
struct TileSums_64x8_arm64_NEON_DotProd{
    static uint64_t popcount_sumcoord(
        uint64_t& sum_xcoord, uint64_t& sum_ycoord,
        const BinaryTile_64x8_arm64_NEON& tile
    ){
        return popcount_sumcoord_64x8_arm64_NEON_DotProd(sum_xcoord, sum_ycoord, tile);
    }
};
#endif

void add_tests_Waterfill_64x8_arm64_NEON(UnitTestDatabase& database){
    database.add<Test_Waterfill_TileSums_64x8_arm64_NEON<Waterfill_64x8_arm64_NEON>>("64x8_arm64_NEON");
}
#ifdef PA_AutoDispatch_arm64_18_DotProd
void add_tests_Waterfill_64x8_arm64_NEON_DotProd(UnitTestDatabase& database){
    database.add<Test_Waterfill_TileSums_64x8_arm64_NEON<TileSums_64x8_arm64_NEON_DotProd>>("64x8_arm64_NEON_DotProd");
}
#endif



}
}
}
#endif
