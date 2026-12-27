/*  Town Banner Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <format>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_TownBannerDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

TownBannerDetector::TownBannerDetector(Color color)
    : m_color(color)
    , m_white{{
        {0.026, 0.026, 0.400, 0.006},
        {0.026, 0.103, 0.400, 0.003},
        {0.026, 0.040, 0.010, 0.045},
        {0.424, 0.040, 0.010, 0.045},
    }}
    , m_border(0.032, 0.113, 0.390, 0.003)
{}

void TownBannerDetector::make_overlays(VideoOverlaySet& items) const{
    for (const auto& box : m_white){
        items.add(m_color, box);
    }
    items.add(m_color, m_border);
}

bool TownBannerDetector::detect(const ImageViewRGB32& screen){
    if (screen.width() < 640 || screen.height() < 360){
        return false;
    }
    //  Check the white around the name for brightness only, since capture cards can tint it.
    double darkest_padding = 255;
    double brightest_padding = 0;
    for (const auto& box : m_white){
        const ImageStats stats = image_stats(extract_box_reference(screen, box));
        const double brightness = stats.average.sum() / 3;
        if (brightness < 160 || stats.stddev.sum() > 30){
            return false;
        }
        darkest_padding = std::min(darkest_padding, brightness);
        brightest_padding = std::max(brightest_padding, brightness);
    }
    if (brightest_padding - darkest_padding > 20){
        return false;
    }
    //  The dark line along the bottom tells the banner from other white areas.
    const ImageStats border = image_stats(extract_box_reference(screen, m_border));
    return darkest_padding - border.average.sum() / 3 >= 60;
}



namespace{

class Test_TownBannerDetector : public ImageUnitTest{
public:
    Test_TownBannerDetector(const std::string& image, bool detected)
        : ImageUnitTest("PokemonBDSP::TownBannerDetector - " + image, {image})
        , m_detected(detected)
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            bool detected = TownBannerDetector().detect(scaled);
            if (detected != m_detected){
                return std::format("At {}px: expected detected={}, read {}.", width, m_detected, detected);
            }
        }
        return true;
    }

private:
    bool m_detected;
};

}

void add_tests_TownBannerDetector(UnitTestDatabase& database){
    const std::string folder = "PokemonBDSP/TownBannerDetector/";
    for (const char* image : {
        "FloaromaTown_True.png",
        "Route201_Poketch_True.png",
        "Route201_True.png",
        "Route202_True.png",
        "SandgemTown_True.png",
        "TwinleafTown_Poketch_True.png",
        "TwinleafTown_True.png",
    }){
        database.add<Test_TownBannerDetector>(folder + image, true);
    }
    for (const char* image : {
        "FloaromaTown_False.png",
        "Route201_False.png",
        "Route202_False.png",
        "SandgemTown_False.png",
        "TwinleafTown_False.png",
    }){
        database.add<Test_TownBannerDetector>(folder + image, false);
    }

    //  Screens without the banner, from the other detectors' tests.
    for (const char* image : {
        "PoketchDetector/RoamerOnRoute201.png",
        "PoketchDetector/RoamerOnRoute202.png",
        "DialogDetector/FloaromaOldManOneLine_True.png",
        "DialogDetector/JubilifeUnknownNameTab_True.png",
        "ItemWheelDetector/PokeMart_True.png",
        "ItemWheelDetector/SolaceonDayCareBikeLeft_True.png",
        "MenuDetector/Bag_8_01.png",
        "MenuDetector/Home_False.png",
        "MenuDetector/NotMenu_Battle.png",
        "MenuDetector/OverworldSandgemMart_False.png",
    }){
        database.add<Test_TownBannerDetector>(std::string("PokemonBDSP/") + image, false);
    }
}


}
}
}
