/*  Poketch Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_PoketchDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


SmallPoketchDetector::SmallPoketchDetector(Color color)
    : m_color(color)
    , m_button(0.968, 0.170, 0.022, 0.120)
{}
void SmallPoketchDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_button);
}
bool SmallPoketchDetector::detect(const ImageViewRGB32& screen){
    ImageStats stats = image_stats(extract_box_reference(screen, m_button));
    return stats.average.sum() > 100 && is_solid(stats, {0.79, 0.04, 0.17}, 0.15, 30);
}


MarkingMapRoute202Detector::MarkingMapRoute202Detector(Color color)
    : m_color(color)
    , m_poketch(color)
    , m_icon(0.7854, 0.2287, 0.0063, 0.0130)
{}
void MarkingMapRoute202Detector::make_overlays(VideoOverlaySet& items) const{
    m_poketch.make_overlays(items);
    items.add(m_color, m_icon);
}
bool MarkingMapRoute202Detector::detect(const ImageViewRGB32& screen){
    if (!m_poketch.detect(screen)){
        return false;
    }
    //  Count the dark pixels.
    //  The icon fills most of the box, and the player's own marker is hollow there.
    ImageViewRGB32 icon = extract_box_reference(screen, m_icon);
    size_t dark = 0;
    for (size_t y = 0; y < icon.height(); y++){
        for (size_t x = 0; x < icon.width(); x++){
            uint32_t pixel = icon.pixel(x, y);
            uint32_t sum = ((pixel >> 16) & 255) + ((pixel >> 8) & 255) + (pixel & 255);
            dark += sum < 130 ? 1 : 0;
        }
    }
    size_t total = icon.width() * icon.height();
    return total > 0 && (double)dark / (double)total > 0.5;
}



namespace{

class Test_PoketchDetector : public ImageUnitTest{
public:
    Test_PoketchDetector(const std::string& image, bool poketch, bool route202)
        : ImageUnitTest("PokemonBDSP::PoketchDetector - " + image, {image})
        , m_poketch(poketch)
        , m_route202(route202)
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            bool poketch = SmallPoketchDetector().detect(scaled);
            bool route202 = MarkingMapRoute202Detector().detect(scaled);
            if (poketch != m_poketch || route202 != m_route202){
                return std::format(
                    "At {}px: expected Poketch/Route 202 {}/{}, read {}/{}.", width,
                    m_poketch, m_route202, poketch, route202
                );
            }
        }
        return true;
    }

private:
    bool m_poketch;
    bool m_route202;
};

}

void add_tests_PoketchDetector(UnitTestDatabase& database){
    database.add<Test_PoketchDetector>("PokemonBDSP/PoketchDetector/RoamerOnRoute202.png", true, true);
    database.add<Test_PoketchDetector>("PokemonBDSP/PoketchDetector/RoamerOnRoute201.png", true, false);
    database.add<Test_PoketchDetector>("PokemonBDSP/PoketchDetector/RoamerOnRoute214.png", true, false);
    //  On Route 202, between blinks of the roamer's icon. Only the player's own marker shows.
    database.add<Test_PoketchDetector>("PokemonBDSP/PoketchDetector/RoamerIconBlinkedOff.png", true, false);
    database.add<Test_PoketchDetector>("PokemonBDSP/TownBannerDetector/Route201_Poketch_True.png", true, false);
    database.add<Test_PoketchDetector>("PokemonBDSP/TownBannerDetector/TwinleafTown_Poketch_True.png", true, false);

    //  Screens without the Poketch, from the other detectors' tests.
    for (const char* image : {
        "DialogDetector/FloaromaOldManOneLine_True.png",
        "ItemWheelDetector/PokeMart_True.png",
        "ItemWheelDetector/Route209OnBike_True.png",
        "ItemWheelDetector/Surfing_True.png",
        "MenuDetector/NotMenu_Battle.png",
        "MenuDetector/OverworldOreburghMine_False.png",
        "MenuDetector/OverworldSandgemMart_False.png",
    }){
        database.add<Test_PoketchDetector>(std::string("PokemonBDSP/") + image, false, false);
    }
}


}
}
}
