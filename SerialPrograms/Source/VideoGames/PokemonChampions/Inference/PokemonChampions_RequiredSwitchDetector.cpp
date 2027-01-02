/*  Required Switch Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Session.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_RequiredSwitchDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

using namespace Kernels::Waterfill;

namespace{

//  The header of the panel that describes a Pokemon: the L button, two tabs, and the R button.
const ImageFloatBox HEADER_BOX(0.3240, 0.0898, 0.4339, 0.0676);
//  Next to the letters of the L and R buttons.
const ImageFloatBox L_BUTTON_BOX(0.3464, 0.1130, 0.0036, 0.0222);
const ImageFloatBox R_BUTTON_BOX(0.7312, 0.1130, 0.0036, 0.0222);
//  Between the buttons and the tabs.
const ImageFloatBox HEADER_LEFT_BOX(0.3708, 0.1037, 0.0125, 0.0370);
const ImageFloatBox HEADER_RIGHT_BOX(0.6979, 0.1037, 0.0125, 0.0370);
//  In the rounded outer end of each tab, so that a long text can't reach it.
const ImageFloatBox LEFT_TAB_BOX(0.3917, 0.1130, 0.0052, 0.0185);
const ImageFloatBox RIGHT_TAB_BOX(0.6844, 0.1130, 0.0052, 0.0185);

//  Where the B button of "(B) Back" can be. The text is aligned to the right, so the button is
//  further left in languages with a longer text.
const ImageFloatBox BACK_BUTTON_AREA(0.8542, 0.9315, 0.1354, 0.0481);

bool detect_panel(const ImageViewRGB32& screen){
    //  The limits are a bit above what the test images have on all capture cards.
    auto is_button = [&](const ImageFloatBox& box){
        //  The buttons have a slight gradient.
        return is_white(extract_box_reference(screen, box), 600, 15);
    };
    auto is_header = [&](const ImageFloatBox& box){
        //  The battle is visible through the header.
        return is_solid(extract_box_reference(screen, box), {0.235, 0.17, 0.595}, 0.12, 20);
    };
    auto is_selected = [&](const ImageFloatBox& box){
        //  The selected tab goes from yellow (0.48, 0.52, 0.00) to green (0.39, 0.61, 0.00).
        return is_solid(extract_box_reference(screen, box), {0.435, 0.56, 0.005}, 0.10);
    };
    return is_button(L_BUTTON_BOX) && is_button(R_BUTTON_BOX) &&
        is_header(HEADER_LEFT_BOX) && is_header(HEADER_RIGHT_BOX) &&
        is_selected(LEFT_TAB_BOX) != is_selected(RIGHT_TAB_BOX);
}

//  The B button is a white disk with a dark letter.
bool is_back_button(const ImageViewRGB32& area, const WaterfillObject& object, size_t screen_height){
    const double height = (double)object.height() / screen_height;
    if (height < 0.025 || height > 0.031){
        return false;
    }
    if (object.aspect_ratio() < 0.9 || object.aspect_ratio() > 1.1){
        return false;
    }
    //  A disk fills 79% of its box, but the letter isn't white.
    if (object.area_ratio() < 0.45 || object.area_ratio() > 0.65){
        return false;
    }
    //  Unlike the characters of the text, it is white on both sides.
    const ImageViewRGB32 button = extract_box_reference(area, object);
    return is_white(extract_box_reference(button, ImageFloatBox(0.10, 0.40, 0.10, 0.20)), 600, 25) &&
        is_white(extract_box_reference(button, ImageFloatBox(0.80, 0.40, 0.10, 0.20)), 600, 25);
}

bool detect_back_button(const ImageViewRGB32& screen){
    const ImageViewRGB32 area = extract_box_reference(screen, BACK_BUTTON_AREA);
    PackedBinaryMatrix matrix = compress_rgb32_to_binary_min(area, 190, 190, 190);
    //  The button is about 0.028 x 0.028 of the screen height, and it fills half of that.
    const size_t min_area = (size_t)(0.0003 * screen.height() * screen.height());
    std::unique_ptr<WaterfillSession> session = make_WaterfillSession(matrix);
    std::unique_ptr<WaterfillIterator> iter = session->make_iterator(min_area);
    WaterfillObject object;
    while (iter->find_next(object, false)){
        if (is_back_button(area, object, screen.height())){
            return true;
        }
    }
    return false;
}

}


bool detect_pokemon_list(const ImageViewRGB32& screen){
    return screen && detect_panel(screen);
}
bool detect_required_switch(const ImageViewRGB32& screen){
    return detect_pokemon_list(screen) && !detect_back_button(screen);
}

void make_required_switch_overlays(VideoOverlaySet& items){
    items.add(COLOR_GREEN, HEADER_BOX);
    items.add(COLOR_GREEN, BACK_BUTTON_AREA);
}



class Test_RequiredSwitchDetector : public ImageUnitTest{
public:
    Test_RequiredSwitchDetector(const std::string& image, bool expected)
        : ImageUnitTest("PokemonChampions::RequiredSwitchDetector - " + image, {image})
        , m_expected(expected)
    {}

private:
    UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        if (detect_required_switch(images[0]) != m_expected){
            return m_expected ? "The switch isn't detected." : "There is no required switch.";
        }
        return true;
    }

    const bool m_expected;
};

void add_tests_RequiredSwitchDetector(UnitTestDatabase& database){
    auto add = [&](const std::string& image, bool expected){
        database.add<Test_RequiredSwitchDetector>("PokemonChampions/Battle/" + image, expected);
    };
    //  Fainted, U-turn, Emergency Exit, and fainted in Doubles.
    add("RequiredSwitch_1.png", true);
    add("RequiredSwitch_2.png", true);
    add("RequiredSwitch_3.png", true);
    add("RequiredSwitch_4.png", true);
    //  The background is white where the B button would be.
    add("RequiredSwitch_5.png", true);
    //  Both Pokemon fainted in Doubles.
    add("RequiredSwitch_6.png", true);
    //  Opened from the menu, to switch instead of using a move.
    add("OptionalSwitch_1.png", false);
    add("OptionalSwitch_2.png", false);
    add("OptionalSwitch_3.png", false);
    //  With a message over it.
    add("OptionalSwitch_4.png", false);
    add("Singles_1.png", false);
    add("Doubles_1.png", false);
    add("Dialog_English_1.png", false);
    add("Text_English_3.png", false);
}


}
}
}
