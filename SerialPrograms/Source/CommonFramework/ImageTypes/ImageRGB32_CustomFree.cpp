/*  Image (RGB32) custom free
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <utility>
#include "ImageRGB32_CustomFree.h"

namespace PokemonAutomation{



ImageRGB32_CustomFree::ImageRGB32_CustomFree(
    void* buffer, size_t width, size_t height, std::function<void()> freer
)
    : m_buffer(buffer)
    , m_width(width)
    , m_height(height)
    , m_freer(std::move(freer))
{}

ImageRGB32_CustomFree::~ImageRGB32_CustomFree(){
    if (m_freer){
        m_freer();
    }
}

ImageRGB32_CustomFree::ImageRGB32_CustomFree(ImageRGB32_CustomFree&& x)
    : m_buffer(x.m_buffer)
    , m_width(x.m_width)
    , m_height(x.m_height)
    , m_freer(std::move(x.m_freer))
{
    x.m_buffer = nullptr;
    x.m_width = 0;
    x.m_height = 0;
    //  A moved-from `std::function` is valid but unspecified: libc++ leaves the
    //  source callable, which would free the buffer twice. Clear it.
    x.m_freer = std::function<void()>();
}

void ImageRGB32_CustomFree::operator=(ImageRGB32_CustomFree&& x){
    if (this == &x){
        return;
    }
    //  Free our own buffer before taking over.
    if (m_freer){
        m_freer();
    }

    m_buffer = x.m_buffer;
    m_width = x.m_width;
    m_height = x.m_height;
    m_freer = std::move(x.m_freer);

    x.m_buffer = nullptr;
    x.m_width = 0;
    x.m_height = 0;
    //  Clear the source, like in the move constructor.
    x.m_freer = std::function<void()>();
}


ImageViewRGB32 ImageRGB32_CustomFree::get_view() const{
    if (m_buffer == nullptr){
        return ImageViewRGB32();
    }
    return ImageViewRGB32(
        (uint32_t*)m_buffer,
        //  Round the row up to PA_ALIGNMENT, the same layout ImageRGB32(w, h) uses,
        //  so every row starts aligned. ImageViewPlanar32's (width, height) ctor
        //  already does this rounding.
        ImageViewPlanar32(m_width, m_height).bytes_per_row(),
        m_width,
        m_height
    );
}



}