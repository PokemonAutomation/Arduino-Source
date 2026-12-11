/*  SDL Camera Format
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Map the pixel formats and color spaces of SDL camera frames to the YUV frame
 *  description the converters take.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_SDLCameraFormat_H
#define PokemonAutomation_VideoPipeline_SDLCameraFormat_H

#ifdef PA_SDL

#include <optional>
#include <string>
#include <vector>
#include <SDL3/SDL_pixels.h>
#include "CommonFramework/VideoPipeline/YUVFrameConversion.h"

namespace PokemonAutomation{


struct SDLCameraFormat{
    FramePixelFormat pixel_format;
    YUVFrameColorSpace color_space;
    Kernels::YUVColorRange color_range;
};

//  Only YUY2, IYUV and NV12: the formats a `VideoFormat` can name, so the only ones
//  a camera can be started with. Return nothing for any other, like MJPEG or RGB.
//  The color space only sets the matrix and range: anything but BT.601 and BT.709
//  is left to the converter to pick by height, and anything but full range is limited.
std::optional<SDLCameraFormat> map_SDL_camera_format(SDL_PixelFormat format, SDL_Colorspace colorspace);

//  The planes of a frame whose pixels are one buffer, as SDL lays it out: the planes
//  follow each other, and "pitch" is the bytes per row of the first plane. IYUV's chroma
//  planes have half the pitch, rounded up. NV12's chroma plane has the pitch rounded up to even.
YUVFrameView make_SDL_camera_view(
    const SDLCameraFormat& format,
    size_t width, size_t height,
    const void* pixels, size_t pitch
);


//  SDL's camera IDs are new for every run. Name each camera by its SDL name and
//  its place among the cameras with that name, like "Webcam#1".
std::vector<std::string> make_device_names(const std::vector<std::string>& sdl_names);

//  The camera for a source to open again after it lost its own: the first in "sdl_names"
//  with the name "sdl_name" that is not "taken" (by another source). Ordinals can't be
//  used: they shift when another camera with the name comes or goes.
std::optional<size_t> find_camera_to_reopen(
    const std::vector<std::string>& sdl_names,
    const std::vector<bool>& taken,
    const std::string& sdl_name
);



}
#endif
#endif
