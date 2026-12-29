/*  Menu Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string_view>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_MenuDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


namespace{

constexpr double STRIPE_TOP = 0.110;
constexpr double STRIPE_TOP_BELOW_BANNER = 0.170;
constexpr double STRIPE_BOTTOM = 0.598;

//  Each column sits in the gap right of an icon, clear of the "NEW" tag on
//  its top right corner. The tag on TOWN MAP extends into a column at 0.160.
constexpr double STRIPE_LEFT = 0.166;

ImageFloatBox menu_stripe(size_t index, bool skip_new_banner){
    double top = skip_new_banner ? STRIPE_TOP_BELOW_BANNER : STRIPE_TOP;
    return ImageFloatBox(STRIPE_LEFT + 0.166 * (double)index, top, 0.015, STRIPE_BOTTOM - top);
}

} //  namespace

MenuDetector::MenuDetector(Color color, bool skip_new_banner)
    : m_color(color)
    , m_line0(menu_stripe(0, skip_new_banner))
    , m_line1(menu_stripe(1, skip_new_banner))
    , m_line2(menu_stripe(2, skip_new_banner))
    , m_line3(menu_stripe(3, skip_new_banner))
    , m_line4(menu_stripe(4, skip_new_banner))
    , m_cross(0.20, 0.15, 0.60, 0.37)
    , m_panel_top(0.150, 0.100, 0.700, 0.015)
    , m_panel_left(0.150, 0.125, 0.020, 0.460)
    , m_panel_right(0.835, 0.125, 0.015, 0.460)
    , m_footer(0.050, 0.963, 0.600, 0.025)
    , m_confirm_button(0.736, 0.960, 0.022, 0.038)
    , m_confirm_button_with_swap(0.653, 0.960, 0.022, 0.038)
    , m_save_button(0.835, 0.960, 0.024, 0.038)
    , m_close_button(0.915, 0.960, 0.024, 0.038)
    , m_save_heading(0.920, 0.755, 0.070, 0.040)
    , m_save_background(0.973, 0.820, 0.020, 0.065)
    , m_save_shortcut(0.936, 0.826, 0.029, 0.053)
{}

void MenuDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_line0);
    items.add(m_color, m_line1);
    items.add(m_color, m_line2);
    items.add(m_color, m_line3);
    items.add(m_color, m_line4);
    items.add(m_color, m_cross);
    items.add(m_color, m_panel_top);
    items.add(m_color, m_panel_left);
    items.add(m_color, m_panel_right);
    items.add(m_color, m_footer);
    items.add(m_color, m_confirm_button);
    items.add(m_color, m_confirm_button_with_swap);
    items.add(m_color, m_save_button);
    items.add(m_color, m_close_button);
    items.add(m_color, m_save_heading);
    items.add(m_color, m_save_background);
    items.add(m_color, m_save_shortcut);
}
//  A/R/B prompts and the Save shortcut have dark neutral button backgrounds
//  and light lettering. Check their contrast without OCR or image resources.
static bool has_menu_button(const ImageViewRGB32& patch){
    size_t dark = 0;
    size_t light = 0;
    for (size_t y = 0; y < patch.height(); y++){
        for (size_t x = 0; x < patch.width(); x++){
            const uint32_t pixel = patch.pixel(x, y);
            const int r = (pixel >> 16) & 0xff;
            const int g = (pixel >> 8) & 0xff;
            const int b = pixel & 0xff;
            const int low = std::min(r, std::min(g, b));
            const int high = std::max(r, std::max(g, b));
            if (high - low < 35){
                dark += high < 160;
                light += low > 200;
            }
        }
    }
    const double pixels = (double)patch.width() * patch.height();
    return pixels > 0 && dark / pixels >= 0.15 && light / pixels >= 0.08;
}

//  Recognize the menu by its white panel edges, cyan footer, and contrasting
//  button prompts. Also require the Save heading and cyan background so similar
//  panels outside the X menu do not pass on the panel edges alone.
bool MenuDetector::detect_menu_chrome(const ImageViewRGB32& screen) const{
    //  The surrounding panel remains the same with six or eight unlocked icons.
    for (const ImageFloatBox& box : {m_panel_top, m_panel_left, m_panel_right}){
        if (!is_white(image_stats(extract_box_reference(screen, box)))){
            return false;
        }
    }
    const ImageStats footer = image_stats(extract_box_reference(screen, m_footer));
    if (footer.average.b < footer.average.r + 35 ||
        footer.average.g < footer.average.r + 20 || footer.stddev.sum() > 60){
        return false;
    }
    //  Unlocking the Swap prompt shifts A Confirm left. Require the same
    //  button contrast at either documented footer position, with all other
    //  panel, footer and Save checks unchanged.
    if (!has_menu_button(extract_box_reference(screen, m_confirm_button)) &&
        !has_menu_button(extract_box_reference(screen, m_confirm_button_with_swap))){
        return false;
    }
    for (const ImageFloatBox& box : {m_save_button, m_close_button, m_save_shortcut}){
        if (!has_menu_button(extract_box_reference(screen, box))){
            return false;
        }
    }
    //  Require both the light Save heading and its cyan background as well.
    const ImageStats heading = image_stats(extract_box_reference(screen, m_save_heading));
    const ImageStats background = image_stats(extract_box_reference(screen, m_save_background));
    return heading.average.r > 180 && heading.average.g > 180 && heading.average.b > 180 &&
        heading.stddev.sum() > 30 &&
        background.average.g > background.average.r + 40 &&
        background.average.b > background.average.r + 40 && background.stddev.sum() < 90;
}

// First recognize the menu's surrounding panel and controls. If that fails,
//  fall back to the original layout check: white gaps between icon columns and
//  enough image variation across the icon area to reject a blank white screen.
bool MenuDetector::detect(const ImageViewRGB32& screen){
    if (detect_menu_chrome(screen)){
        return true;
    }
    ImageStats stats0 = image_stats(extract_box_reference(screen, m_line0));
    if (!is_white(stats0)){
        return false;
    }
    ImageStats stats1 = image_stats(extract_box_reference(screen, m_line1));
    if (!is_white(stats1)){
        return false;
    }
    ImageStats stats2 = image_stats(extract_box_reference(screen, m_line2));
    if (!is_white(stats2)){
        return false;
    }
    ImageStats stats3 = image_stats(extract_box_reference(screen, m_line3));
    if (!is_white(stats3)){
        return false;
    }
    ImageStats stats4 = image_stats(extract_box_reference(screen, m_line4));
    if (!is_white(stats4)){
        return false;
    }
    ImageStats cross = image_stats(extract_box_reference(screen, m_cross));
//    cout << cross.average << cross.stddev << endl;
    if (cross.stddev.sum() < 100){
        return false;
    }
    return true;
}


MenuWatcher::MenuWatcher(Color color, bool skip_new_banner)
    : MenuDetector(color, skip_new_banner)
    , VisualInferenceCallback("MenuWatcher")
{}
void MenuWatcher::make_overlays(VideoOverlaySet& items) const{
    MenuDetector::make_overlays(items);
}
bool MenuWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    return detect(frame);
}



namespace{

//  Selects full-height columns or columns starting below the NEW tags.
enum class Columns{
    FromTop,
    SkipNewBanner,
};
//  One screenshot and its expected result in each detector mode.
//  std::nullopt skips that mode for this image.
struct MenuCase{
    std::string_view image;
    std::optional<bool> expected_from_top;
    std::optional<bool> expected_skip_new_banner;
};

constexpr auto CASES = std::to_array<MenuCase>({
    //  image                              expected_from_top  expected_skip_new_banner
    {"NewGameBagOptions_True.png",         true,              true},
    {"JubilifeTownMapNew_True.png",        true,              true},
    {"FloaromaMenuThreeNew_True.png",      true,              true},
    {"Home_False.png",                     false,             false},
    {"OverworldSandgemMart_False.png",     false,             false},
    {"OverworldOreburghMine_False.png",    false,             false},
    {"IntroDialog_False.png",              false,             false},
    {"IntroBarry_False.png",               false,             false},
    {"FloaromaOldManDialog_False.png",     false,             false},
    {"FloaromaCloudShadows_False.png",     false,             false},

    {"Options_4.png",                      true,              std::nullopt},
    {"Pokemon_6.png",                      true,              std::nullopt},
    {"Capsules_8.png",                     true,              std::nullopt},
    {"Bag_6.png",                          true,              std::nullopt},
    {"TrainerCard_6_06.png",               true,              std::nullopt},
    {"TrainerCard_6_08.png",               true,              std::nullopt},
    {"TrainerCard_6_07.png",               true,              std::nullopt},
    {"SelectionAnimation.png",             true,              std::nullopt},

    {"Bag_6_01.png",                       true,              true},
    {"Bag_6_02.png",                       true,              true},
    {"Bag_6_03.png",                       true,              true},
    {"Bag_6_04.png",                       true,              true},
    {"Options_6_01.png",                   true,              true},
    {"Options_6_02.png",                   true,              true},
    {"Options_6_03.png",                   true,              true},
    {"Options_6_04.png",                   true,              true},
    {"Pokedex_6_01.png",                   true,              true},
    {"Pokedex_6_02.png",                   true,              true},
    {"Pokedex_6_03.png",                   true,              true},
    {"Pokemon_6_01.png",                   true,              true},
    {"Pokemon_6_02.png",                   true,              true},
    {"Pokemon_6_03.png",                   true,              true},
    {"Pokemon_6_04.png",                   true,              true},
    {"TownMap_6_01.png",                   true,              true},
    {"TownMap_6_02.png",                   true,              true},
    {"TownMap_6_03.png",                   true,              true},
    {"TownMap_6_04.png",                   true,              true},
    {"TownMap_6_05.png",                   true,              true},
    {"TrainerCard_6_01.png",               true,              true},
    {"TrainerCard_6_02.png",               true,              true},
    {"TrainerCard_6_03.png",               true,              true},
    {"TrainerCard_6_04.png",               true,              true},
    {"TrainerCard_6_05.png",               true,              true},
});

//  Verifies one detector mode on one screenshot, including the image-test color distortions.
class Test_MenuDetector : public ImageUnitTest{
public:
    Test_MenuDetector(std::string_view image, Columns columns, bool expected)
        : ImageUnitTest(
            std::format("PokemonBDSP::MenuDetector{} - PokemonBDSP/MenuDetector/{}",
                columns == Columns::SkipNewBanner ? "(skip_new_banner)" : "", image),
            {std::format("PokemonBDSP/MenuDetector/{}", image)}
        )
        , m_columns(columns)
        , m_expected(expected)
    {}

    virtual UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        MenuDetector detector(COLOR_RED, /*skip_new_banner=*/m_columns == Columns::SkipNewBanner);
        const bool detected = detector.detect(images[0]);
        if (detected != m_expected){
            return std::format("Expected menu detected={}, read {}.", m_expected, detected);
        }
        return true;
    }

private:
    Columns m_columns = Columns::FromTop;
    bool m_expected = false;
};

} //  namespace

void add_tests_MenuDetector(UnitTestDatabase& database){
    for (const MenuCase& c : CASES){
        if (c.expected_from_top.has_value()){
            database.add<Test_MenuDetector>(c.image, Columns::FromTop, *c.expected_from_top);
        }
        if (c.expected_skip_new_banner.has_value()){
            database.add<Test_MenuDetector>(c.image, Columns::SkipNewBanner, *c.expected_skip_new_banner);
        }
    }
}

} //  namespace PokemonBDSP
} //  namespace NintendoSwitch
} //  namespace PokemonAutomation
