/*  SDL Camera Format
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef PA_SDL

#include <map>
#include "SDLCameraFormat.h"

namespace PokemonAutomation{


std::optional<SDLCameraFormat> map_SDL_camera_format(SDL_PixelFormat format, SDL_Colorspace colorspace){
    SDLCameraFormat ret{FramePixelFormat::YUYV, YUVFrameColorSpace::Unspecified, Kernels::YUVColorRange::Limited};
    switch (format){
    case SDL_PIXELFORMAT_YUY2:
        ret.pixel_format = FramePixelFormat::YUYV;
        break;
    case SDL_PIXELFORMAT_IYUV:
        ret.pixel_format = FramePixelFormat::YUV420P;
        break;
    case SDL_PIXELFORMAT_NV12:
        ret.pixel_format = FramePixelFormat::NV12;
        break;
    default:
        return std::nullopt;
    }

    switch (SDL_COLORSPACEMATRIX(colorspace)){
    case SDL_MATRIX_COEFFICIENTS_BT709:
        ret.color_space = YUVFrameColorSpace::BT709;
        break;
    case SDL_MATRIX_COEFFICIENTS_BT601:
    case SDL_MATRIX_COEFFICIENTS_BT470BG:
        ret.color_space = YUVFrameColorSpace::BT601;
        break;
    default:
        break;
    }
    if (SDL_COLORSPACERANGE(colorspace) == SDL_COLOR_RANGE_FULL){
        ret.color_range = Kernels::YUVColorRange::Full;
    }
    return ret;
}


YUVFrameView make_SDL_camera_view(
    const SDLCameraFormat& format,
    size_t width, size_t height,
    const void* pixels, size_t pitch
){
    YUVFrameView view;
    view.pixel_format = format.pixel_format;
    view.width = width;
    view.height = height;
    view.color_space = format.color_space;
    view.color_range = format.color_range;

    const uint8_t* y_plane = (const uint8_t*)pixels;
    view.planes[0] = {y_plane, pitch};
    const size_t chroma_rows = (height + 1) / 2;
    switch (format.pixel_format){
    case FramePixelFormat::YUV420P:{
        const size_t chroma_pitch = (pitch + 1) / 2;
        view.planes[1] = {y_plane + pitch * height, chroma_pitch};
        view.planes[2] = {view.planes[1].data + chroma_pitch * chroma_rows, chroma_pitch};
        break;
    }
    case FramePixelFormat::NV12:
        view.planes[1] = {y_plane + pitch * height, (pitch + 1) & ~(size_t)1};
        break;
    default:
        break;
    }
    return view;
}


std::vector<std::string> make_device_names(const std::vector<std::string>& sdl_names){
    std::map<std::string, size_t> counts;
    std::vector<std::string> ret;
    for (const std::string& name : sdl_names){
        ret.emplace_back(name + "#" + std::to_string(counts[name]++));
    }
    return ret;
}

std::optional<size_t> find_camera_to_reopen(
    const std::vector<std::string>& sdl_names,
    const std::vector<bool>& taken,
    const std::string& sdl_name
){
    for (size_t c = 0; c < sdl_names.size(); c++){
        if (sdl_names[c] == sdl_name && !(c < taken.size() && taken[c])){
            return c;
        }
    }
    return std::nullopt;
}



}
#endif
