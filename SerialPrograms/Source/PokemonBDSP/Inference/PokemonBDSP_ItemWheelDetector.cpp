/*  Registered Item Wheel Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_ItemWheelDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Inside each of the four arrows, near its wide end.
const ImageFloatBox WHEEL_ARROW_UP   (0.4953, 0.3500, 0.0083, 0.0056);
const ImageFloatBox WHEEL_ARROW_DOWN (0.4953, 0.4769, 0.0083, 0.0056);
const ImageFloatBox WHEEL_ARROW_LEFT (0.4625, 0.4093, 0.0031, 0.0148);
const ImageFloatBox WHEEL_ARROW_RIGHT(0.5339, 0.4093, 0.0031, 0.0148);
//  The white of the center circle, right of the "L".
const ImageFloatBox WHEEL_CENTER     (0.5083, 0.4019, 0.0042, 0.0148);
//  Along the top border of each item box.
const ImageFloatBox WHEEL_BORDER_UP   (0.4531, 0.0611, 0.0938, 0.0037);
const ImageFloatBox WHEEL_BORDER_DOWN (0.4531, 0.5611, 0.0938, 0.0037);
const ImageFloatBox WHEEL_BORDER_LEFT (0.3125, 0.3111, 0.0938, 0.0037);
const ImageFloatBox WHEEL_BORDER_RIGHT(0.5938, 0.3111, 0.0938, 0.0037);


//  Blue for a box with an item, gray for an empty one.
static bool is_border(const ImageViewRGB32& screen, const ImageFloatBox& box){
    ImageStats stats = image_stats(extract_box_reference(screen, box));
    if (stats.stddev.sum() > 20){
        return false;
    }
    const FloatPixel& c = stats.average;
    bool blue = c.b > 160 && c.b > c.r + 100;
    bool gray = c.sum() > 300 && c.sum() < 420
        && std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}) < 15;
    return blue || gray;
}


ItemWheelDetector::ItemWheelDetector(bool shown, Color color)
    : m_shown(shown)
    , m_color(color)
{}
void ItemWheelDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, WHEEL_ARROW_UP);
    items.add(m_color, WHEEL_ARROW_DOWN);
    items.add(m_color, WHEEL_ARROW_LEFT);
    items.add(m_color, WHEEL_ARROW_RIGHT);
    items.add(m_color, WHEEL_CENTER);
    items.add(m_color, WHEEL_BORDER_UP);
    items.add(m_color, WHEEL_BORDER_DOWN);
    items.add(m_color, WHEEL_BORDER_LEFT);
    items.add(m_color, WHEEL_BORDER_RIGHT);
}
bool ItemWheelDetector::wheel_shown(const ImageViewRGB32& screen){
    for (const ImageFloatBox& box : {WHEEL_ARROW_UP, WHEEL_ARROW_DOWN, WHEEL_ARROW_LEFT, WHEEL_ARROW_RIGHT, WHEEL_CENTER}){
        constexpr double WHEEL_WHITE_MIN_RGB_SUM = 600;
        constexpr double WHEEL_WHITE_MAX_STDDEV_SUM = 40;
        if (!is_white(image_stats(extract_box_reference(screen, box)), WHEEL_WHITE_MIN_RGB_SUM, WHEEL_WHITE_MAX_STDDEV_SUM)){
            return false;
        }
    }
    for (const ImageFloatBox& box : {WHEEL_BORDER_UP, WHEEL_BORDER_DOWN, WHEEL_BORDER_LEFT, WHEEL_BORDER_RIGHT}){
        if (!is_border(screen, box)){
            return false;
        }
    }
    return true;
}
bool ItemWheelDetector::detect(const ImageViewRGB32& screen){
    return wheel_shown(screen) == m_shown;
}



namespace{

struct ItemWheelCase{
    std::string_view image;
    bool shown;
};

class Test_ItemWheelDetector : public ImageUnitTest{
public:
    explicit Test_ItemWheelDetector(const ItemWheelCase& test)
        : ImageUnitTest(std::format("PokemonBDSP::ItemWheelDetector - {}", test.image), {std::string(test.image)})
        , m_shown(test.shown)
    {}

    virtual UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        const bool shown = ItemWheelDetector::wheel_shown(images[0]);
        if (shown != m_shown){
            return std::format("Expected item wheel shown={}, read {}.", m_shown, shown);
        }
        return true;
    }

private:
    bool m_shown;
};

}

void add_tests_ItemWheelDetector(UnitTestDatabase& database){
    static constexpr std::array<ItemWheelCase, 10> CASES{{
        {"PokemonBDSP/ItemWheelDetector/SolaceonDayCareBikeLeft_True.png", true},
        {"PokemonBDSP/ItemWheelDetector/SolaceonDayCareBikeDown_True.png", true},
        {"PokemonBDSP/ItemWheelDetector/Route209OnBike_True.png", true},
        {"PokemonBDSP/ItemWheelDetector/Surfing_True.png", true},
        {"PokemonBDSP/ItemWheelDetector/PokeMart_True.png", true},
        //  Screens without the wheel, from the other detectors' tests.
        {"PokemonBDSP/DialogDetector/FloaromaCloudShadows_False.png", false},
        {"PokemonBDSP/MenuDetector/OverworldSandgemMart_False.png", false},
        {"PokemonBDSP/MenuDetector/OverworldOreburghMine_False.png", false},
        {"PokemonBDSP/MenuDetector/Bag_8_01.png", false},
        {"PokemonBDSP/MenuDetector/Synthetic_White.png", false},
    }};
    for (const ItemWheelCase& test : CASES){
        database.add<Test_ItemWheelDetector>(test);
    }
}


}
}
}
