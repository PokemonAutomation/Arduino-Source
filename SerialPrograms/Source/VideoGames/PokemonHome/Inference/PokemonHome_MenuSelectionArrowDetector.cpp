/*  Menu Selection Arrow Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/ImageMatch/WaterfillTemplateMatcher.h"
#include "CommonTools/Images/WaterfillUtilities.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonHome_MenuSelectionArrowDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{
namespace{

//  Covers the Move and Check Summary rows across the box grid and both ends of the arrow pulse.
const ImageFloatBox MENU_ARROW_SEARCH_BOX(0.09, 0.175, 0.44, 0.385);
constexpr uint32_t MIN_ARROW_COLOR = 0xff41a796;
constexpr uint32_t MAX_ARROW_COLOR = 0xff7dfff4;

bool has_highlighted_item(const ImageViewRGB32& screen, const ImageFloatBox& arrow){
    //  Sample the orange selection pill between the arrow tip and the menu item text.
    const ImageFloatBox highlight(
        arrow.x + 2 * arrow.width, arrow.y + 0.35 * arrow.height,
        0.65 * arrow.width, 0.30 * arrow.height
    );
    const FloatPixel color = image_average(extract_box_reference(screen, highlight));
    return color.r > 190 && color.g > 100 && color.r - color.g > 30 && color.b < 80;
}

}

void MenuSelectionArrowDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, MENU_ARROW_SEARCH_BOX);
}

std::optional<ImageFloatBox> MenuSelectionArrowDetector::detect(const ImageViewRGB32& screen) const{
    if (!screen){
        return std::nullopt;
    }

    static const ImageMatch::WaterfillTemplateMatcher matcher(
        "PokemonHome/SelectionArrows/MenuSelectionArrow.png", Color(MIN_ARROW_COLOR), Color(MAX_ARROW_COLOR), 100
    );
    const ImageViewRGB32 region = extract_box_reference(screen, MENU_ARROW_SEARCH_BOX);
    const double scale = screen.height() / 1080.0;
    const size_t min_area = std::max<size_t>(1, size_t(850 * scale * scale));
    const size_t max_area = std::max(min_area, size_t(1900 * scale * scale));
    std::optional<ImageFloatBox> result;
    match_template_by_waterfill(
        screen.size(), region, matcher, {{MIN_ARROW_COLOR, MAX_ARROW_COLOR}}, {min_area, max_area}, 55,
        [&](Kernels::Waterfill::WaterfillObject& object){
            const ImageFloatBox arrow = translate_to_parent(screen, MENU_ARROW_SEARCH_BOX, object);
            if (!has_highlighted_item(screen, arrow)){
                return false;
            }
            result = arrow;
            return true;
        }
    );
    return result;
}

MenuSelectionArrowWatcher::MenuSelectionArrowWatcher(Color color, std::optional<ImageFloatBox> previous_arrow)
    : MenuSelectionArrowDetector(color)
    , VisualInferenceCallback("MenuSelectionArrowWatcher")
    , m_previous_arrow(previous_arrow)
{}

bool MenuSelectionArrowWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    m_last_detected = detect(frame);
    if (m_last_detected && m_previous_arrow){
        //  Adjacent menu items are 92 pixels apart at 1080p. The arrow also pulses horizontally.
        constexpr double ROW_SPACING = 92.0 / 1080;
        const double delta_x = m_last_detected->x - m_previous_arrow->x;
        const double delta_y = m_last_detected->y - m_previous_arrow->y;
        if (std::abs(delta_x) > 0.02 || std::abs(delta_y - ROW_SPACING) > 0.02){
            m_last_detected.reset();
        }
    }
    return m_last_detected.has_value();
}


class Test_MenuSelectionArrowDetector : public ImageUnitTest{
public:
    Test_MenuSelectionArrowDetector(const std::string& image, std::optional<ImagePixelBox> expected = std::nullopt)
        : ImageUnitTest("PokemonHome::MenuSelectionArrowDetector - " + image, {image})
        , m_expected(expected)
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        const auto arrow = MenuSelectionArrowDetector().detect(images[0]);
        if (!arrow){
            return m_expected ? UnitTestResult("Expected a menu selection arrow.") : UnitTestResult(true);
        }
        if (!m_expected){
            return "Unexpected menu selection arrow.";
        }
        const ImagePixelBox bounds = floatbox_to_pixelbox(images[0], *arrow);
        if (bounds.center_x() < m_expected->min_x || bounds.center_x() > m_expected->max_x
            || bounds.center_y() < m_expected->min_y || bounds.center_y() > m_expected->max_y
        ){
            return "Unexpected arrow center at (" + std::to_string(bounds.center_x()) + ", "
                + std::to_string(bounds.center_y()) + ").";
        }
        return true;
    }

private:
    std::optional<ImagePixelBox> m_expected;
};

class Test_MenuSelectionArrowMovement : public ImageUnitTest{
public:
    Test_MenuSelectionArrowMovement()
        : ImageUnitTest("PokemonHome::MenuSelectionArrowDetector - Moving down to Check Summary", {
            "PokemonHome/SummaryMenu/Move_TopRight.png",
            "PokemonHome/SummaryMenu/CheckSummary_TopRight_ArrowLeft.png",
            "PokemonHome/SummaryMenu/CheckSummary_TopRight_ArrowRight.png",
            "PokemonHome/SummaryMenu/CheckSummary_BottomRight.png",
        })
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        MenuSelectionArrowWatcher initial(COLOR_RED);
        if (!initial.process_frame(images[0], WallClock())){
            return "Could not find the initial arrow.";
        }
        MenuSelectionArrowWatcher moved_down(COLOR_RED, initial.last_detected());
        if (moved_down.process_frame(images[0], WallClock())){
            return "Accepted the initial arrow before it moved.";
        }
        if (moved_down.process_frame(images[3], WallClock())){
            return "Accepted an arrow more than one row down.";
        }
        if (!moved_down.process_frame(images[1], WallClock()) || !moved_down.process_frame(images[2], WallClock())){
            return "Did not accept both pulse frames after moving down one row.";
        }

        MenuSelectionArrowWatcher same_row(COLOR_RED, moved_down.last_detected());
        if (same_row.process_frame(images[1], WallClock())){
            return "Accepted horizontal pulse as a move down.";
        }
        return true;
    }
};

void add_tests_MenuSelectionArrowDetector(UnitTestDatabase& database){
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/Move_TopLeft.png", ImagePixelBox(230, 242, 244, 256));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/CheckSummary_TopLeft_ArrowLeft.png", ImagePixelBox(232, 334, 246, 348));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/CheckSummary_TopLeft_ArrowRight.png", ImagePixelBox(249, 334, 263, 348));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/Move_TopRight.png", ImagePixelBox(939, 242, 953, 256));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/CheckSummary_TopRight_ArrowRight.png", ImagePixelBox(937, 334, 951, 348));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/CheckSummary_TopRight_ArrowLeft.png", ImagePixelBox(920, 334, 934, 348));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/Move_BottomRight.png", ImagePixelBox(919, 440, 933, 454));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/CheckSummary_BottomRight.png", ImagePixelBox(919, 532, 933, 546));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/Move_BottomLeft.png", ImagePixelBox(230, 440, 244, 454));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryMenu/CheckSummary_BottomLeft.png", ImagePixelBox(241, 532, 255, 546));
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/BoxView/SelectionArrow_Normal_Grid_Row0_Column1_01.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/GBA-Origin-ElgatoHD60Pro-NV12.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/squirtle_Shiny_GBA.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/wartortle_Shiny_GBA.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/blastoise_Shiny_Galar.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/scyther_Shiny.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/raticate_Shiny.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/seel_Shiny_GBA.png");
    database.add<Test_MenuSelectionArrowDetector>("PokemonHome/SummaryScreen/slowpoke_Shiny.png");
    database.add<Test_MenuSelectionArrowMovement>();
}

}
}
}
