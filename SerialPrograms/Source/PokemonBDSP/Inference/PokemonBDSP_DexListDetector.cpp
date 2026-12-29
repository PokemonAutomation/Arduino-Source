/*  Pokedex List Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_DexListDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


const ImageFloatBox DEX_CURSOR_ROW(0.60, 0.50, 0.35, 0.06); //  orange
//  The rows right above and below the cursor. One row past the cursor is enough: a bigger box
//  still looks like the background when it holds only one row.
const ImageFloatBox DEX_ROW_ABOVE(0.60, 0.40, 0.35, 0.06);
const ImageFloatBox DEX_ROW_BELOW(0.60, 0.60, 0.35, 0.06);


static bool is_background(const ImageViewRGB32& screen, const ImageFloatBox& box){
    FloatPixel average = image_stats(extract_box_reference(screen, box)).average;
    return average.b > average.r + 60;
}


DexListDetector::DexListDetector(DexListCheck check, Color color)
    : m_check(check)
    , m_color(color)
{}
void DexListDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, DEX_CURSOR_ROW);
    switch (m_check){
    case DexListCheck::Open:
        break;
    case DexListCheck::AtTop:
        items.add(m_color, DEX_ROW_ABOVE);
        break;
    case DexListCheck::AtBottom:
        items.add(m_color, DEX_ROW_BELOW);
        break;
    }
}
bool DexListDetector::list_open(const ImageViewRGB32& screen){
    FloatPixel average = image_stats(extract_box_reference(screen, DEX_CURSOR_ROW)).average;
    return average.r > average.b + 110
        && average.g > 110 && average.g < 200 && average.b < 110;
}
bool DexListDetector::at_top(const ImageViewRGB32& screen){
    return list_open(screen) && is_background(screen, DEX_ROW_ABOVE);
}
bool DexListDetector::at_bottom(const ImageViewRGB32& screen){
    return list_open(screen) && is_background(screen, DEX_ROW_BELOW);
}
bool DexListDetector::detect(const ImageViewRGB32& screen){
    switch (m_check){
    case DexListCheck::Open:
        return list_open(screen);
    case DexListCheck::AtTop:
        return at_top(screen);
    case DexListCheck::AtBottom:
        return at_bottom(screen);
    }
    return false;
}



class Test_DexListDetector : public ImageUnitTest{
public:
    Test_DexListDetector(const std::string& image, bool open, bool top, bool bottom)
        : ImageUnitTest("PokemonBDSP::DexListDetector - " + image, {image})
        , m_open(open)
        , m_top(top)
        , m_bottom(bottom)
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            bool open = DexListDetector::list_open(scaled);
            bool top = DexListDetector::at_top(scaled);
            bool bottom = DexListDetector::at_bottom(scaled);
            if (open != m_open || top != m_top || bottom != m_bottom){
                return std::format(
                    "At {}px: expected open/top/bottom {}/{}/{}, read {}/{}/{}.", width,
                    m_open, m_top, m_bottom, open, top, bottom
                );
            }
        }
        return true;
    }

private:
    bool m_open;
    bool m_top;
    bool m_bottom;
};

void add_tests_DexListDetector(UnitTestDatabase& database){
    const std::string folder = "PokemonBDSP/DexListDetector/";
    database.add<Test_DexListDetector>(folder + "Top_001.png", true, true, false);
    database.add<Test_DexListDetector>(folder + "NearTop_002.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "Middle_075.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "Middle_113.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "NearBottom_139.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "Bottom_140.png", true, false, true);
    for (const char* image : {"Home_False.png", "OverworldSandgemMart_False.png", "IntroDialog_False.png",
        "NotMenu_Battle.png", "Pokedex_6_01.png"}){
        database.add<Test_DexListDetector>(std::string("PokemonBDSP/MenuDetector/") + image, false, false, false);
    }
}


}
}
}
