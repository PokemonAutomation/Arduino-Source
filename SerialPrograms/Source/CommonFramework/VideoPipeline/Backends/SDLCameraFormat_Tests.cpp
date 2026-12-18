/*  SDL Camera Format Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "SDLCameraFormat_Tests.h"

#ifdef PA_SDL

#include <cstdlib>
#include <format>
#include <string>
#include <SDL3/SDL_surface.h>
#include "SDLCameraFormat.h"

namespace PokemonAutomation{
namespace{

using Kernels::YUVColorRange;

//  How far a pixel may be from its color after the trip through YUV, as SDL and
//  our kernels round differently.
constexpr int TOLERANCE = 6;


//  Return an error if the format doesn't map to the expected description.
std::string check_format(
    SDL_PixelFormat format, SDL_Colorspace colorspace,
    FramePixelFormat pixel_format, YUVFrameColorSpace color_space, YUVColorRange color_range
){
    const std::optional<SDLCameraFormat> mapped = map_SDL_camera_format(format, colorspace);
    if (!mapped){
        return std::format("{}: not mapped. ", SDL_GetPixelFormatName(format));
    }
    if (mapped->pixel_format != pixel_format || mapped->color_space != color_space || mapped->color_range != color_range){
        return std::format(
            "{} 0x{:x}: got pixel format {}, space {}, range {}. ",
            SDL_GetPixelFormatName(format), (unsigned)colorspace,
            (int)mapped->pixel_format, (int)mapped->color_space, (int)mapped->color_range
        );
    }
    return "";
}


//  Let SDL convert a picture of 4 colors to "format", then read the surface with
//  `make_SDL_camera_view()` and convert it back. The 4 blocks are even-aligned, so
//  every chroma sample is of one color. Return an error if the colors don't come back.
std::string check_surface(SDL_PixelFormat format, int width){
    constexpr int HEIGHT = 6;
    const int split_x = width / 2 / 2 * 2;
    const int split_y = 4;
    const uint32_t COLORS[4] = {0xffc83c78, 0xff1ea0dc, 0xfff0e614, 0xff141414};

    SDL_Surface* rgb = SDL_CreateSurface(width, HEIGHT, SDL_PIXELFORMAT_ARGB8888);
    if (rgb == nullptr){
        return "Unable to create a surface. ";
    }
    for (int c = 0; c < 4; c++){
        const SDL_Rect rect{
            c % 2 == 0 ? 0 : split_x, c / 2 == 0 ? 0 : split_y,
            c % 2 == 0 ? split_x : width - split_x, c / 2 == 0 ? split_y : HEIGHT - split_y
        };
        SDL_FillSurfaceRect(rgb, &rect, COLORS[c]);
    }
    SDL_Surface* yuv = SDL_ConvertSurfaceAndColorspace(rgb, format, nullptr, SDL_COLORSPACE_BT709_LIMITED, 0);
    SDL_DestroySurface(rgb);
    if (yuv == nullptr){
        return "SDL can't convert to the format. ";
    }

    std::string error;
    const std::optional<SDLCameraFormat> mapped = map_SDL_camera_format(yuv->format, SDL_GetSurfaceColorspace(yuv));
    if (!mapped){
        error = "The surface's format isn't mapped. ";
    }else{
        const YUVFrameView view = make_SDL_camera_view(*mapped, yuv->w, yuv->h, yuv->pixels, yuv->pitch);
        const ImageRGB32 image = convert_YUV_frame_to_ImageRGB32(view, false);
        if (!image){
            error = "The view doesn't convert. ";
        }
        for (int y = 0; y < HEIGHT && error.empty(); y++){
            for (int x = 0; x < width && error.empty(); x++){
                const uint32_t expected = COLORS[(y < split_y ? 0 : 2) + (x < split_x ? 0 : 1)];
                const uint32_t pixel = image.pixel(x, y);
                for (int shift : {16, 8, 0}){
                    if (std::abs((int)((pixel >> shift) & 0xff) - (int)((expected >> shift) & 0xff)) > TOLERANCE){
                        error = std::format("Pixel ({}, {}) is 0x{:x}, not 0x{:x}. ", x, y, pixel, expected);
                        break;
                    }
                }
            }
        }
    }
    SDL_DestroySurface(yuv);
    return error.empty() ? error : std::string(SDL_GetPixelFormatName(format)) + " " + std::to_string(width) + ": " + error;
}


class Test_SDLCameraFormat : public UnitTest{
public:
    enum class Case{ PixelFormats, ColorSpaces, Unsupported, Surfaces };

    Test_SDLCameraFormat(const char* name, Case test_case)
        : UnitTest(std::string("VideoPipeline::SDLCameraFormat - ") + name)
        , m_case(test_case)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr auto UNSPECIFIED = YUVFrameColorSpace::Unspecified;
        constexpr auto BT601 = YUVFrameColorSpace::BT601;
        constexpr auto BT709 = YUVFrameColorSpace::BT709;
        std::string error;
        switch (m_case){
        case Case::PixelFormats:
            error += check_format(SDL_PIXELFORMAT_YUY2, SDL_COLORSPACE_BT709_LIMITED, FramePixelFormat::YUYV, BT709, YUVColorRange::Limited);
            error += check_format(SDL_PIXELFORMAT_IYUV, SDL_COLORSPACE_BT709_LIMITED, FramePixelFormat::YUV420P, BT709, YUVColorRange::Limited);
            error += check_format(SDL_PIXELFORMAT_NV12, SDL_COLORSPACE_BT709_LIMITED, FramePixelFormat::NV12, BT709, YUVColorRange::Limited);
            break;
        case Case::ColorSpaces:{
            error += check_format(SDL_PIXELFORMAT_YUY2, SDL_COLORSPACE_BT601_LIMITED, FramePixelFormat::YUYV, BT601, YUVColorRange::Limited);
            error += check_format(SDL_PIXELFORMAT_YUY2, SDL_COLORSPACE_BT709_FULL, FramePixelFormat::YUYV, BT709, YUVColorRange::Full);
            //  JPEG is BT.601 full range.
            error += check_format(SDL_PIXELFORMAT_NV12, SDL_COLORSPACE_JPEG, FramePixelFormat::NV12, BT601, YUVColorRange::Full);
            //  BT.470BG is the same matrix as BT.601.
            const SDL_Colorspace bt470bg = (SDL_Colorspace)SDL_DEFINE_COLORSPACE(
                SDL_COLOR_TYPE_YCBCR, SDL_COLOR_RANGE_LIMITED, SDL_COLOR_PRIMARIES_BT470BG,
                SDL_TRANSFER_CHARACTERISTICS_BT601, SDL_MATRIX_COEFFICIENTS_BT470BG, SDL_CHROMA_LOCATION_LEFT
            );
            error += check_format(SDL_PIXELFORMAT_YUY2, bt470bg, FramePixelFormat::YUYV, BT601, YUVColorRange::Limited);
            //  Not declared: the converter picks by height, and the range is limited.
            error += check_format(SDL_PIXELFORMAT_YUY2, SDL_COLORSPACE_UNKNOWN, FramePixelFormat::YUYV, UNSPECIFIED, YUVColorRange::Limited);
            break;
        }
        case Case::Unsupported:
            for (SDL_PixelFormat format : {
                SDL_PIXELFORMAT_MJPG, SDL_PIXELFORMAT_UNKNOWN, SDL_PIXELFORMAT_XRGB8888,
                SDL_PIXELFORMAT_YVYU, SDL_PIXELFORMAT_P010,
                //  YUV, but no `VideoFormat` names them.
                SDL_PIXELFORMAT_UYVY, SDL_PIXELFORMAT_YV12, SDL_PIXELFORMAT_NV21
            }){
                if (map_SDL_camera_format(format, SDL_COLORSPACE_BT709_LIMITED)){
                    error += std::format("{} is mapped. ", SDL_GetPixelFormatName(format));
                }
            }
            break;
        case Case::Surfaces:
            //  Width 22 has an odd IYUV chroma pitch of 11. Width 20 has an even one.
            for (SDL_PixelFormat format : {SDL_PIXELFORMAT_YUY2, SDL_PIXELFORMAT_IYUV, SDL_PIXELFORMAT_NV12}){
                for (int width : {20, 22}){
                    error += check_surface(format, width);
                }
            }
            break;
        }
        if (!error.empty()){
            return error;
        }
        return true;
    }

private:
    Case m_case;
};


}


void add_tests_SDLCameraFormat(UnitTestDatabase& database){
    using Case = Test_SDLCameraFormat::Case;
    database.add<Test_SDLCameraFormat>("PixelFormats", Case::PixelFormats);
    database.add<Test_SDLCameraFormat>("Color spaces", Case::ColorSpaces);
    database.add<Test_SDLCameraFormat>("Unsupported", Case::Unsupported);
    database.add<Test_SDLCameraFormat>("SDL surfaces", Case::Surfaces);
}



}
#else
namespace PokemonAutomation{
void add_tests_SDLCameraFormat(UnitTestDatabase&){}
}
#endif
