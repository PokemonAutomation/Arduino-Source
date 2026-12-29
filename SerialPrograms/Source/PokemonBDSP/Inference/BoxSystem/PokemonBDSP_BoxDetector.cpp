/*  Box Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <array>
#include <format>
#include <string_view>
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_BoxDetector.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


BoxDetector::BoxDetector(Color color)
    : m_color(color)
    , m_left(0.265, 0.09, 0.03, 0.04)
    , m_right(0.650, 0.09, 0.03, 0.04)
    , m_bottom(0.02, 0.97, 0.10, 0.02)
    , m_box_list(0.312, 0.885, 0.028, 0.035)
    , m_search(0.525, 0.885, 0.035, 0.035)
{}
void BoxDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_left);
    items.add(m_color, m_right);
    items.add(m_color, m_bottom);
    items.add(m_color, m_box_list);
    items.add(m_color, m_search);
}
bool BoxDetector::detect(const ImageViewRGB32& screen){
    ImageStats left = image_stats(extract_box_reference(screen, m_left));
//    cout << left.average << left.stddev << endl;
    if (!is_solid(left, {0.274119, 0.355324, 0.370557})){
        return false;
    }
    ImageStats right = image_stats(extract_box_reference(screen, m_right));
//    cout << right.average << right.stddev << endl;
    if (!is_solid(right, {0.274119, 0.355324, 0.370557})){
        return false;
    }
    ImageStats bottom = image_stats(extract_box_reference(screen, m_bottom));
//    cout << bottom.average << bottom.stddev << endl;
    if (!is_solid(bottom, {0.190353, 0.327458, 0.482189})){
        return false;
    }

    //  The pink "Box List" and "Search" buttons.
    ImageStats box_list = image_stats(extract_box_reference(screen, m_box_list));
//    cout << box_list.average << box_list.stddev << endl;
    if (!is_solid(box_list, {0.412621, 0.284790, 0.302589}, 0.05)){
        return false;
    }
    ImageStats search = image_stats(extract_box_reference(screen, m_search));
//    cout << search.average << search.stddev << endl;
    if (!is_solid(search, {0.412621, 0.284790, 0.302589}, 0.05)){
        return false;
    }
    return true;
}



BoxWatcher::BoxWatcher(Color color)
    : BoxDetector(color)
    , VisualInferenceCallback("BoxWatcher")
{}
void BoxWatcher::make_overlays(VideoOverlaySet& items) const{
    BoxDetector::make_overlays(items);
}
bool BoxWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    return detect(frame);
}



namespace{

struct BoxCase{
    std::string_view image;
    bool detected;
};

class Test_BoxDetector : public ImageUnitTest{
public:
    explicit Test_BoxDetector(const BoxCase& test)
        : ImageUnitTest(std::format("PokemonBDSP::BoxDetector - {}", test.image), {std::string(test.image)})
        , m_detected(test.detected)
    {}

    virtual UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        const bool detected = BoxDetector().detect(images[0]);
        if (detected != m_detected){
            return std::format("Expected box system detected={}, read {}.", m_detected, detected);
        }
        return true;
    }

private:
    bool m_detected;
};

}

void add_tests_BoxDetector(UnitTestDatabase& database){
    static constexpr std::array<BoxCase, 15> CASES{{
        {"PokemonBDSP/BoxDetector/box_1.png", true},
        {"PokemonBDSP/BoxDetector/box_2.png", true},
        {"PokemonBDSP/BoxDetector/box_3.png", true},
        {"PokemonBDSP/BoxDetector/box_4.png", true},
        {"PokemonBDSP/BoxDetector/box_5.png", true},
        {"PokemonBDSP/BoxDetector/box_8.png", true},
        {"PokemonBDSP/BoxDetector/box_37.png", true},
        {"PokemonBDSP/BoxDetector/box_38.png", true},
        {"PokemonBDSP/BoxDetector/box_39.png", true},
        {"PokemonBDSP/BoxDetector/box_40.png", true},
        //  Screens without the box system, from the other detectors' tests.
        {"PokemonBDSP/SummaryReader/Page1/magby_eng.png", false},
        {"PokemonBDSP/MenuDetector/Pokemon_6_01.png", false},
        {"PokemonBDSP/MenuDetector/NotMenu_Bag.png", false},
        {"PokemonBDSP/MenuDetector/OverworldSandgemMart_False.png", false},
        {"PokemonBDSP/MenuDetector/Synthetic_White.png", false},
    }};
    for (const BoxCase& test : CASES){
        database.add<Test_BoxDetector>(test);
    }
}




}
}
}
