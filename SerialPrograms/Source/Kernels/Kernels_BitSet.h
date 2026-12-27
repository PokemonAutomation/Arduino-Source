/*  Bit Scanning
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_BitSet_H
#define PokemonAutomation_Kernels_BitSet_H

#include <stdint.h>
#include <string.h>
#include <vector>
#include "Common/Compiler.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace Kernels{


//  Used in Waterfill/Kernels_Waterfill_Session.tpp to record the tile traversal during waterfill
class BitSet2D{
    static constexpr size_t WORD_BITS = 32;
    using vtype = uint32_t;

public:
    BitSet2D() = default;
    BitSet2D(size_t width, size_t height)
        : m_width(width)
        , m_dense((width*height + WORD_BITS - 1) / WORD_BITS)
    {
//        cout << width << " x " << height << endl;
        memset(m_dense.data(), 0, m_dense.size() * sizeof(uint32_t));
    }

    PA_FORCE_INLINE void clear(){
        for (uint64_t i : m_sparse){
            size_t current_x = (uint32_t)i;
            size_t current_y = (size_t)(i >> 32);
            size_t index = current_x + current_y * m_width;
            m_dense[index / WORD_BITS] = 0;
        }
        m_sparse.clear();
    }

    //  Return the number of set bits (aka True bits).
    PA_FORCE_INLINE size_t count() const{
        return m_sparse.size();
    }
    //  Get the position of the i-th set bit (aka True bit) without clearing it.
    //  `i` must be less than `count()`. The bits are in the order they were set.
    PA_FORCE_INLINE void get_position(size_t& x, size_t& y, size_t i) const{
        uint64_t position = m_sparse[i];
        x = (uint32_t)position;
        y = (size_t)(position >> 32);
    }

    PA_FORCE_INLINE bool get(size_t x, size_t y) const{
        size_t index = x + y * m_width;
        size_t word = index / WORD_BITS;
        size_t shift = index % WORD_BITS;
        uint32_t mask = (uint32_t)1 << shift;
        return m_dense[word] & mask;
    }
    PA_FORCE_INLINE bool set(size_t x, size_t y){
        size_t index = x + y * m_width;
        size_t word = index / WORD_BITS;
        size_t shift = index % WORD_BITS;
        uint32_t& ref = m_dense[word];
        uint32_t value = ref;
        uint32_t mask = (uint32_t)1 << shift;
        if (value & mask){
            return true;
        }else{
            ref = value | mask;
            m_sparse.emplace_back(x | ((uint64_t)y << 32));
            return false;
        }
    }
    PA_FORCE_INLINE bool pop(size_t& x, size_t& y){
        while (!m_sparse.empty()){
            size_t current = m_sparse.back();
            m_sparse.pop_back();
            size_t current_x = (uint32_t)current;
            size_t current_y = (size_t)(current >> 32);
            size_t index = current_x + current_y * m_width;
            size_t word = index / WORD_BITS;
            size_t shift = index % WORD_BITS;
            uint32_t& ref = m_dense[word];
            uint32_t value = ref;
            uint32_t mask = (uint32_t)1 << shift;
            if (value & mask){
                ref = value & ~mask;
                x = current_x;
                y = current_y;
                return true;
            }
        }
        return false;
    }


private:
    size_t m_width;
    //  One bit for each position (x, y), row by row, packed into 32-bit words. Tells quickly
    //  if a bit is set (aka True).
    std::vector<vtype> m_dense;
    //  The positions of the set bits (aka True bits), in the order they were set. Lets `pop()`
    //  and `clear()` go straight to the set bits instead of scanning all of `m_dense`.
    //  In each element, the low 32 bits are x and the high 32 bits are y.
    std::vector<uint64_t> m_sparse;
};






}
}
#endif
