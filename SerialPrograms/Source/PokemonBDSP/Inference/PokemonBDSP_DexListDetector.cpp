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
//  Part of the bar along the top, right of the counts.
const ImageFloatBox DEX_TOP_BAR(0.62, 0.01, 0.04, 0.08);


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
    case DexListCheck::Sinnoh:
        items.add(m_color, DEX_TOP_BAR);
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
bool DexListDetector::is_national(const ImageViewRGB32& screen){
    FloatPixel average = image_stats(extract_box_reference(screen, DEX_TOP_BAR)).average;
    return list_open(screen) && average.r > average.b + 60;
}
bool DexListDetector::entry_seen(const ImageViewRGB32& screen, int row){
    //  The icon in the cursor's row, moved to the row wanted.
    ImageFloatBox box(0.641, 0.500 + 0.1 * row, 0.042, 0.068);
    ImageViewRGB32 icon = extract_box_reference(screen, box);
    //  Icons have dark outlines. The "?" and the background have no dark pixels.
    size_t dark = 0;
    for (size_t y = 0; y < icon.height(); y++){
        for (size_t x = 0; x < icon.width(); x++){
            Color pixel(icon.pixel(x, y));
            if ((int)pixel.red() + pixel.green() + pixel.blue() < 260){
                dark++;
            }
        }
    }
    return (double)dark > 0.01 * (double)(icon.width() * icon.height());
}
bool DexListDetector::detect(const ImageViewRGB32& screen){
    switch (m_check){
    case DexListCheck::Open:
        return list_open(screen);
    case DexListCheck::AtTop:
        return at_top(screen);
    case DexListCheck::AtBottom:
        return at_bottom(screen);
    case DexListCheck::Sinnoh:
        return list_open(screen) && !is_national(screen);
    }
    return false;
}



class Test_DexListDetector : public ImageUnitTest{
public:
    Test_DexListDetector(const std::string& image, bool open, bool top, bool bottom, bool national = false)
        : ImageUnitTest("PokemonBDSP::DexListDetector - " + image, {image})
        , m_open(open)
        , m_top(top)
        , m_bottom(bottom)
        , m_national(national)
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
            if (DexListDetector::is_national(scaled) != m_national){
                return std::format("At {}px: expected national {}, read {}.", width, m_national, !m_national);
            }
        }
        return true;
    }

private:
    bool m_open;
    bool m_top;
    bool m_bottom;
    bool m_national;
};

//  Which rows show a seen entry, from 3 above the cursor to 3 below it.
class Test_DexEntrySeen : public ImageUnitTest{
public:
    Test_DexEntrySeen(const std::string& image, std::string expected)
        : ImageUnitTest("PokemonBDSP::DexListDetector::entry_seen - " + image, {image})
        , m_expected(std::move(expected))
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            std::string read;
            for (int row = -3; row <= 3; row++){
                read += DexListDetector::entry_seen(scaled, row) ? 'Y' : '-';
            }
            if (read != m_expected){
                return std::format("At {}px: expected {}, read {}.", width, m_expected, read);
            }
        }
        return true;
    }

private:
    std::string m_expected;
};

void add_tests_DexListDetector(UnitTestDatabase& database){
    const std::string folder = "PokemonBDSP/DexListDetector/";
    database.add<Test_DexListDetector>(folder + "Top_001.png", true, true, false);
    database.add<Test_DexListDetector>(folder + "NearTop_002.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "Middle_075.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "Middle_113.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "NearBottom_139.png", true, false, false);
    database.add<Test_DexListDetector>(folder + "Bottom_140.png", true, false, true);
    database.add<Test_DexListDetector>(folder + "SinnohSwitched_Top_001.png", true, true, false);
    database.add<Test_DexListDetector>(folder + "National_Top_001.png", true, true, false, true);
    database.add<Test_DexEntrySeen>(folder + "Top_001.png", "---YYYY");
    database.add<Test_DexEntrySeen>(folder + "NearTop_002.png", "--YYYYY");
    database.add<Test_DexEntrySeen>(folder + "Middle_075.png", "YYY-YYY");
    database.add<Test_DexEntrySeen>(folder + "Middle_113.png", "------Y");
    database.add<Test_DexEntrySeen>(folder + "NearBottom_139.png", "Y---Y--");
    database.add<Test_DexEntrySeen>(folder + "Bottom_140.png", "---Y---");
    database.add<Test_DexEntrySeen>(folder + "SinnohSwitched_Top_001.png", "---YYYY");
    database.add<Test_DexEntrySeen>(folder + "National_Top_001.png", "-------");
    for (const char* image : {"Home_False.png", "OverworldSandgemMart_False.png", "IntroDialog_False.png",
        "NotMenu_Battle.png", "Pokedex_6_01.png"}){
        database.add<Test_DexListDetector>(std::string("PokemonBDSP/MenuDetector/") + image, false, false, false);
    }
}


}
}
}
