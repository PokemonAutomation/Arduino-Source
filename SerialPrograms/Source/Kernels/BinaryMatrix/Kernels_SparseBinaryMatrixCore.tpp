/*  Sparse Binary Matrix Base
 *
 *  From: https://github.com/PokemonAutomation/Arduino-Source
 *
 */

#ifndef PokemonAutomation_Kernels_SparseBinaryMatrixCore_TPP
#define PokemonAutomation_Kernels_SparseBinaryMatrixCore_TPP

#include "Kernels_SparseBinaryMatrixCore.h"

#include <iostream>
using std::cout;
using std::endl;

namespace PokemonAutomation{
namespace Kernels{



//  Rule of 5

template <typename Tile>
SparseBinaryMatrixCore<Tile>::~SparseBinaryMatrixCore(){}
template <typename Tile>
SparseBinaryMatrixCore<Tile>::SparseBinaryMatrixCore(SparseBinaryMatrixCore&& x) noexcept
    : m_logical_width(x.m_logical_width)
    , m_logical_height(x.m_logical_height)
    , m_tile_width(x.m_tile_width)
    , m_tile_height(x.m_tile_height)
    , m_data(std::move(x.m_data))
{
    x.m_logical_width = 0;
    x.m_logical_height = 0;
    x.m_tile_width = 0;
    x.m_tile_height = 0;
}
template <typename Tile>
void SparseBinaryMatrixCore<Tile>::operator=(SparseBinaryMatrixCore&& x) noexcept{
    m_logical_width = x.m_logical_width;
    m_logical_height = x.m_logical_height;
    m_tile_width = x.m_tile_width;
    m_tile_height = x.m_tile_height;
    m_data = std::move(x.m_data);
    x.m_logical_width = 0;
    x.m_logical_height = 0;
    x.m_tile_width = 0;
    x.m_tile_height = 0;
}
template <typename Tile>
SparseBinaryMatrixCore<Tile>::SparseBinaryMatrixCore(const SparseBinaryMatrixCore& x)
    : m_logical_width(x.m_logical_width)
    , m_logical_height(x.m_logical_height)
    , m_tile_width(x.m_tile_width)
    , m_tile_height(x.m_tile_height)
    , m_data(x.m_data)
{}
template <typename Tile>
void SparseBinaryMatrixCore<Tile>::operator=(const SparseBinaryMatrixCore& x){
    m_logical_width = x.m_logical_width;
    m_logical_height = x.m_logical_height;
    m_tile_width = x.m_tile_width;
    m_tile_height = x.m_tile_height;
    m_data = x.m_data;
}


//  Construction

template <typename Tile>
SparseBinaryMatrixCore<Tile>::SparseBinaryMatrixCore()
    : m_logical_width(0)
    , m_logical_height(0)
    , m_tile_width(0)
    , m_tile_height(0)
{}
template <typename Tile>
SparseBinaryMatrixCore<Tile>::SparseBinaryMatrixCore(size_t width, size_t height)
    : m_logical_width(width)
    , m_logical_height(height)
    , m_tile_width((width + TILE_WIDTH - 1) / TILE_WIDTH)
    , m_tile_height((height + TILE_HEIGHT - 1) / TILE_HEIGHT)
{}
template <typename Tile>
void SparseBinaryMatrixCore<Tile>::clear(){
    m_logical_width = 0;
    m_logical_height = 0;
    m_tile_width = 0;
    m_tile_height = 0;
    m_data.clear();
}
template <typename Tile>
void SparseBinaryMatrixCore<Tile>::set_data(std::vector<IndexedTile> tiles){
    m_data = std::move(tiles);
    std::sort(m_data.begin(), m_data.end(), CompareIndex());
}

template <typename Tile>
void SparseBinaryMatrixCore<Tile>::operator|=(const SparseBinaryMatrixCore& x){
    m_logical_width = std::max(m_logical_width, x.m_logical_width);
    m_logical_height = std::max(m_logical_height, x.m_logical_height);
    m_tile_width = std::max(m_tile_width, x.m_tile_width);
    m_tile_height = std::max(m_tile_height, x.m_tile_height);

    //  Combine the tiles that both matrices store, and count the tiles that only `x` stores.
    //  Both lists are sorted, so each search can start where the last one ended.
    size_t new_tile_count = 0;
    auto iter = m_data.begin();
    for (const IndexedTile& x_tile : x.m_data){
        iter = std::lower_bound(iter, m_data.end(), x_tile, CompareIndex());
        if (iter == m_data.end() || x_tile.index < iter->index){
            new_tile_count++;
        }else{
            iter->tile |= x_tile.tile;
        }
    }

    //  Insert the tiles that only `x` stores. Fill `m_data` from the back: move the old tiles
    //  towards the end and put the new tiles between them. This way each old tile moves at
    //  most once, and the old tiles in front of the first new tile stay where they are.
    size_t old_tile_count = m_data.size();
    m_data.resize(old_tile_count + new_tile_count, IndexedTile{TileIndex(0, 0), Tile()});
    auto x_tile = x.m_data.rbegin();
    while (new_tile_count > 0){
        IndexedTile& destination = m_data[old_tile_count + new_tile_count - 1];
        if (old_tile_count > 0 && x_tile->index < m_data[old_tile_count - 1].index){
            //  The last old tile comes after all the remaining tiles of `x`.
            destination = m_data[old_tile_count - 1];
            old_tile_count--;
        }else if (old_tile_count > 0 && !(m_data[old_tile_count - 1].index < x_tile->index)){
            //  Both matrices store this tile, so it is already combined.
            ++x_tile;
        }else{
            //  old tiles are all moved, or the current new tile is after the remaining old tile:
            destination = *x_tile;
            new_tile_count--;
            ++x_tile;
        }
    }
}


template <typename Tile>
const Tile& SparseBinaryMatrixCore<Tile>::ZERO_TILE(){
    static Tile ZERO;
    return ZERO;
}




//  Debugging

template <typename Tile>
std::string SparseBinaryMatrixCore<Tile>::dump() const{
    return dump(0, 0, m_logical_width, m_logical_height);
}
template <typename Tile>
std::string SparseBinaryMatrixCore<Tile>::dump(
    size_t min_x, size_t min_y,
    size_t max_x, size_t max_y
) const{
    std::string str;
    for (size_t r = min_y; r < max_y; r++){
        for (size_t c = min_x; c < max_x; c++){
            str += get(c, r) ? '1' : '0';
        }
        str += "\n";
    }
    return str;
}




template <typename Tile>
PackedBinaryMatrixCore<Tile> SparseBinaryMatrixCore<Tile>::submatrix(
    size_t x, size_t y,
    size_t width, size_t height
) const{
    PackedBinaryMatrixCore<Tile> ret(width, height);

    //  Completely out-of-bounds.
    if (x >= m_logical_width){
        return ret;
    }
    if (y >= m_logical_height){
        return ret;
    }

    //  Partially out-of-bounds.
    width = std::min(width, m_logical_width - x);
    height = std::min(height, m_logical_height - y);

    size_t tile_width = (width + TILE_WIDTH - 1) / TILE_WIDTH;
    size_t tile_height = (height + TILE_HEIGHT - 1) / TILE_HEIGHT;
    size_t tile_shift_x = x / TILE_WIDTH;
    size_t tile_shift_y = y / TILE_HEIGHT;
    size_t bit_shift_x = x % TILE_WIDTH;
    size_t bit_shift_y = y % TILE_HEIGHT;

//    cout << "bit_shift_x = " << bit_shift_x << endl;
//    cout << "bit_shift_y = " << bit_shift_y << endl;

    for (size_t r = 0; r < tile_height; r++){
        for (size_t c = 0; c < tile_width; c++){
            //  For tile in the destination matrix, populate it by extracting
            //  from the 4 tiles that it overlaps in the source.
            size_t src_x = tile_shift_x + c;
            size_t src_y = tile_shift_y + r;
            Tile& tile = ret.tile(c, r);

            //  Upper-left tile is always there.
            this->tile(src_x, src_y).copy_to_shift_pp(tile, bit_shift_x, bit_shift_y);

            bool shift_x = src_x + 1 < m_tile_width && bit_shift_x != 0;
            bool shift_y = src_y + 1 < m_tile_height && bit_shift_y != 0;

            //  Upper-right is there only if horizontally misaligned.
            if (shift_x){
                this->tile(src_x + 1, src_y).copy_to_shift_np(tile, TILE_WIDTH - bit_shift_x, bit_shift_y);
            }

            //  Lower-left is there only if vertically misaligned.
            if (shift_y){
                this->tile(src_x, src_y + 1).copy_to_shift_pn(tile, bit_shift_x, TILE_HEIGHT - bit_shift_y);
            }

            //  Lower-right if both horizontally and vertically misaligned.
            if (shift_x && shift_y){
                this->tile(src_x + 1, src_y + 1).copy_to_shift_nn(tile, TILE_WIDTH - bit_shift_x, TILE_HEIGHT - bit_shift_y);
            }
        }
    }

#if 1
    size_t wbits = width % TILE_WIDTH;
    if (wbits != 0){
        for (size_t r = 0; r < tile_height; r++){
            ret.tile(tile_width - 1, r).clear_padding(wbits, TILE_HEIGHT);
        }
    }
    size_t hbits = height % TILE_HEIGHT;
    if (hbits != 0){
        for (size_t c = 0; c < tile_width; c++){
            ret.tile(c, tile_height - 1).clear_padding(TILE_WIDTH, hbits);
        }
    }
#endif

    return ret;
}







}
}
#endif
