/*  Waterfill Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Kernels_Waterfill_Session_H
#define PokemonAutomation_Kernels_Waterfill_Session_H

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include "Kernels/BinaryMatrix/Kernels_BinaryMatrix.h"
#include "Kernels_Waterfill_Types.h"

namespace PokemonAutomation{
namespace Kernels{
namespace Waterfill{


class WaterfillIterator;

//  Abstract base class for doing waterfill operations
//  Waterfill is finding connected components on in a binary matrix.
//  The implementation is in template derived class `WaterfillSession_t`.
//  It is templated to allow different implementations of SIMD code.
class WaterfillSession{
public:
    virtual ~WaterfillSession() = default;
    virtual void set_source(PackedBinaryMatrix_IB& source) = 0;

    //  Return an iterator over the objects in the source matrix.
    //  The iterator returns only the objects whose area (number of pixels) is in the range
    //  [min_area, max_area]. It skips most of the work for the other objects, such as copying
    //  their pixels. So setting the range here is faster than checking `WaterfillObject::area`
    //  after `find_next()`.
    virtual std::unique_ptr<WaterfillIterator> make_iterator(
        size_t min_area, size_t max_area = SIZE_MAX
    ) = 0;

    //  Get the object at the specific bit position.
    //  The object will be removed from the input matrix.
    //  Return true if there is an object at the bit (x, y); false otherwise.
    //  If keep_mask is true, object.mask_on_image is constructed.
    virtual bool find_object_on_bit(
        WaterfillObject& object, bool keep_mask,
        size_t x, size_t y
    ) = 0;

};
std::unique_ptr<WaterfillSession> make_WaterfillSession();
std::unique_ptr<WaterfillSession> make_WaterfillSession(PackedBinaryMatrix_IB& matrix);



class WaterfillIterator{
public:
    virtual ~WaterfillIterator() = default;

    //  Find next waterfill object from a waterfill session. Objects outside of the area range
    //  given to `make_iterator()` are skipped.
    //  keep_mask: returned WaterfillObject has member var `mask_on_image` assigned that
    //  stores the binary matrix belonging to the pixels of this object. The binary matrix
    //  has the same size as the input image the waterfill session runs on.
    //  Returns false when it reaches the end of iteration. `object` is unchanged in this case.
    virtual bool find_next(WaterfillObject& object, bool keep_mask) = 0;
};




}
}
}
#endif
