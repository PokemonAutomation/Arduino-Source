/*  Packed Binary Matrix Base
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_SparseBinaryMatrixCore_H
#define PokemonAutomation_Kernels_SparseBinaryMatrixCore_H

#include <algorithm>
#include <string>
#include <vector>
#include "Kernels_PackedBinaryMatrixCore.h"

namespace PokemonAutomation{
namespace Kernels{


//  A binary matrix that stores only some of its tiles. All the other unstored tiles
//  are treated as zero.
//  The waterfill algorithm uses it to keep track of the pixels of one object, which
//  often covers only a few tiles of the image.
//  Merging matrices with `operator|=` is fastest in the order top to bottom, left to right:
//  the tiles are stored in this order, so fewer of them have to move.
template <typename TileType>
class SparseBinaryMatrixCore{
public:
    using Tile = TileType;

    //  A stored tile and its position in the matrix.
    struct IndexedTile{
        TileIndex index;
        TileType tile;
    };

public:
    //  Rule of 5
    ~SparseBinaryMatrixCore();
    SparseBinaryMatrixCore(SparseBinaryMatrixCore&& x) noexcept;
    void operator=(SparseBinaryMatrixCore&& x) noexcept;
    SparseBinaryMatrixCore(const SparseBinaryMatrixCore& x);
    void operator=(const SparseBinaryMatrixCore& x);

public:
    //  Construction
    SparseBinaryMatrixCore();
    SparseBinaryMatrixCore(size_t width, size_t height);

    void clear();
    //  Replace the stored tiles. `tiles` can be in any order, but each index must be unique.
    void set_data(std::vector<IndexedTile> tiles);

    //  Set each bit in this matrix that is set in `x`. If `x` is larger, this matrix grows to
    //  cover it. Used to merge waterfill objects.
    void operator|=(const SparseBinaryMatrixCore& x);

public:
    size_t width() const{ return m_logical_width; }
    size_t height() const{ return m_logical_height; }

    //  These are slow.
    bool get(size_t x, size_t y) const;
    void set(size_t x, size_t y, bool set);

    PackedBinaryMatrixCore<TileType> submatrix(size_t x, size_t y, size_t width, size_t height) const;

    std::string dump() const;
    std::string dump(size_t min_x, size_t min_y, size_t max_x, size_t max_y) const;

public:
    //  Tile Access
    size_t tile_width() const{ return m_tile_width; }
    size_t tile_height() const{ return m_tile_height; }

    const TileType& tile(TileIndex index) const;
          TileType& tile(TileIndex index);
    const TileType& tile(size_t x, size_t y) const;
          TileType& tile(size_t x, size_t y);

public:
    //  Word Access
    size_t word64_width() const{ return m_tile_width; }
    size_t word64_height() const{ return m_logical_height; }

    uint64_t word64(size_t x, size_t y) const;
    uint64_t& word64(size_t x, size_t y);

private:
    //  Order the stored tiles by index. The second overload is for finding an index.
    struct CompareIndex{
        bool operator()(const IndexedTile& a, const IndexedTile& b) const{
            return a.index < b.index;
        }
        bool operator()(const IndexedTile& a, const TileIndex& b) const{
            return a.index < b;
        }
    };

    static const TileType& ZERO_TILE();

private:
    static constexpr size_t TILE_WIDTH = TileType::WIDTH;
    static constexpr size_t TILE_HEIGHT = TileType::HEIGHT;

    size_t m_logical_width;
    size_t m_logical_height;
    size_t m_tile_width;
    size_t m_tile_height;
    //  The stored tiles, sorted by index. They are in one block of memory, so a matrix needs
    //  only one allocation for all its tiles.
    std::vector<IndexedTile> m_data;
};






//  Implementations



//  Tile Access

template <typename Tile> PA_FORCE_INLINE
const Tile& SparseBinaryMatrixCore<Tile>::tile(TileIndex index) const{
    auto iter = std::lower_bound(m_data.begin(), m_data.end(), index, CompareIndex());
    if (iter == m_data.end() || index < iter->index){
        return ZERO_TILE();
    }
    return iter->tile;
}
template <typename Tile> PA_FORCE_INLINE
Tile& SparseBinaryMatrixCore<Tile>::tile(TileIndex index){
    auto iter = std::lower_bound(m_data.begin(), m_data.end(), index, CompareIndex());
    if (iter == m_data.end() || index < iter->index){
        iter = m_data.insert(iter, IndexedTile{index, Tile()});
    }
    return iter->tile;
}
template <typename Tile> PA_FORCE_INLINE
const Tile& SparseBinaryMatrixCore<Tile>::tile(size_t x, size_t y) const{
    return tile(TileIndex(x, y));
}
template <typename Tile> PA_FORCE_INLINE
Tile& SparseBinaryMatrixCore<Tile>::tile(size_t x, size_t y){
    return tile(TileIndex(x, y));
}



//  Word Access

template <typename Tile> PA_FORCE_INLINE
uint64_t SparseBinaryMatrixCore<Tile>::word64(size_t x, size_t y) const{
    static_assert(TILE_WIDTH == 64);
    const Tile& tile = this->tile(x, y / TILE_HEIGHT);
    return tile.row(y % TILE_HEIGHT);
}
template <typename Tile> PA_FORCE_INLINE
uint64_t& SparseBinaryMatrixCore<Tile>::word64(size_t x, size_t y){
    static_assert(TILE_WIDTH == 64);
    Tile& tile = this->tile(x, y / TILE_HEIGHT);
    return tile.row(y % TILE_HEIGHT);
}



//  Bit Access

template <typename Tile>
bool SparseBinaryMatrixCore<Tile>::get(size_t x, size_t y) const{
    const Tile& tile = this->tile(x / TILE_WIDTH, y / TILE_HEIGHT);
    return tile.get_bit(x % TILE_WIDTH, y % TILE_HEIGHT);
}
template <typename Tile>
void SparseBinaryMatrixCore<Tile>::set(size_t x, size_t y, bool set){
    Tile& tile = this->tile(x / TILE_WIDTH, y / TILE_HEIGHT);
    tile.set_bit(x % TILE_WIDTH, y % TILE_HEIGHT, set);
}




}
}
#endif
