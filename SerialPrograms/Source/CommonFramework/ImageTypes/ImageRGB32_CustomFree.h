/*  Image (RGB32) custom free
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  An `ImageRGB32` owner that holds a buffer it does not free itself: the caller
 *  gives a freer, and the destructor calls it. For buffers that come from
 *  somewhere else, like a `MemoryPool`.
 *
 *  Movable, not copyable. Moving takes over the buffer and the freer; the
 *  moved-from owner has no buffer, and its destructor does not call the freer.
 *
 *  The buffer must hold `width * height` pixels of `width * sizeof(uint32_t)`
 *  bytes per row, packed.
 *
 */

#ifndef PokemonAutomation_CommonFramework_ImageRGB32_CustomFree_H
#define PokemonAutomation_CommonFramework_ImageRGB32_CustomFree_H

#include <functional>
#include <stddef.h>
#include "ImageRGB32.h"

namespace PokemonAutomation{



class ImageRGB32_CustomFree : public CustomImageRGB32Owner{
public:
    ImageRGB32_CustomFree(void* buffer, size_t width, size_t height, std::function<void()> freer);
    ~ImageRGB32_CustomFree();
    ImageRGB32_CustomFree(ImageRGB32_CustomFree&& x);
    void operator=(ImageRGB32_CustomFree&& x);
    ImageRGB32_CustomFree(const ImageRGB32_CustomFree& x) = delete;
    void operator=(const ImageRGB32_CustomFree& x) = delete;

    virtual ImageViewRGB32 get_view() const override;


private:
    void* m_buffer;
    size_t m_width;
    size_t m_height;
    std::function<void()> m_freer;
};



}
#endif