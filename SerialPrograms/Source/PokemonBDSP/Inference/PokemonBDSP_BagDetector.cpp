/*  Bag Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/ImageFilter.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_BagDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


BagDetector::BagDetector(Color color)
    : m_color(color)
    , m_title_left(0.558, 0.147, 0.020, 0.030)
    , m_title_right(0.905, 0.147, 0.012, 0.030)
    , m_frame(0.991, 0.250, 0.006, 0.450)
{}
void BagDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_title_left);
    items.add(m_color, m_title_right);
    items.add(m_color, m_frame);
}
bool BagDetector::detect(const ImageViewRGB32& screen){
    //  The orange bar on both sides of the pocket's name, and the green frame right of the items.
    return is_solid(extract_box_reference(screen, m_title_left), {0.56, 0.34, 0.10}, 0.12, 30)
        && is_solid(extract_box_reference(screen, m_title_right), {0.56, 0.34, 0.10}, 0.12, 30)
        && is_solid(extract_box_reference(screen, m_frame), {0.28, 0.50, 0.22}, 0.12, 30);
}


BagPocketDetector::BagPocketDetector(Color color)
    : m_color(color)
    , m_bag(color)
{
    //  The lower left edge of each tab, below the red NEW badge.
    //  Any farther left, this can include the edge of the tab before it.
    for (size_t c = 0; c < m_tabs.size(); c++){
        m_tabs[c] = ImageFloatBox(0.571 + 0.0421 * c, 0.098, 0.0045, 0.021);
    }
}
void BagPocketDetector::make_overlays(VideoOverlaySet& items) const{
    m_bag.make_overlays(items);
    for (const ImageFloatBox& box : m_tabs){
        items.add(m_color, box);
    }
}
BagPocket BagPocketDetector::detect(const ImageViewRGB32& screen){
    if (!m_bag.detect(screen)){
        return BagPocket::Unknown;
    }
    BagPocket selected = BagPocket::Unknown;
    for (size_t c = 0; c < m_tabs.size(); c++){
        ImageViewRGB32 edge = extract_box_reference(screen, m_tabs[c]);
        size_t colored = 0;
        for (size_t y = 0; y < edge.height(); y++){
            for (size_t x = 0; x < edge.width(); x++){
                uint32_t pixel = edge.pixel(x, y);
                int r = (pixel >> 16) & 255;
                int g = (pixel >> 8) & 255;
                int b = pixel & 255;
                //  Red when the tabs have focus, blue when the item list does.
                bool red = r > 160 && g * 10 < r * 7 && b * 10 < r * 7;
                bool blue = b > 160 && b > r + 40 && b > g + 20;
                colored += red || blue ? 1 : 0;
            }
        }
        if ((double)colored < 0.12 * edge.width() * edge.height()){
            continue;
        }
        if (selected != BagPocket::Unknown){
            return BagPocket::Unknown;
        }
        selected = (BagPocket)(c + 1);
    }
    return selected;
}


BagPocketWatcher::BagPocketWatcher(Color color, std::chrono::milliseconds duration)
    : BagPocketDetector(color)
    , VisualInferenceCallback("BagPocketWatcher")
    , m_duration(duration)
{}
void BagPocketWatcher::make_overlays(VideoOverlaySet& items) const{
    BagPocketDetector::make_overlays(items);
}
bool BagPocketWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    BagPocket detected = detect(frame);
    if (detected != m_current){
        m_current = detected;
        m_start = timestamp;
    }
    bool steady = detected != BagPocket::Unknown && timestamp - m_start >= m_duration;
    m_last_detected = steady ? detected : BagPocket::Unknown;
    return steady;
}


BagCursorDetector::BagCursorDetector(Color color)
    : m_color(color)
    , m_bag(color)
{
    //  The left side of the red border around the selected row.
    for (size_t c = 0; c < m_rows.size(); c++){
        m_rows[c] = ImageFloatBox(0.431, 0.229 + 0.075 * c, 0.005, 0.020);
    }
}
void BagCursorDetector::make_overlays(VideoOverlaySet& items) const{
    m_bag.make_overlays(items);
    for (const ImageFloatBox& box : m_rows){
        items.add(m_color, box);
    }
}
int BagCursorDetector::detect(const ImageViewRGB32& screen){
    if (!m_bag.detect(screen)){
        return 0;
    }
    double best = 0;
    double second = 0;
    int row = 0;
    for (size_t c = 0; c < m_rows.size(); c++){
        ImageViewRGB32 border = extract_box_reference(screen, m_rows[c]);
        size_t red = 0;
        filter_rgb32_range(red, border, 0xffb50000, 0xffff7777, Color(0), false);
        double score = (double)red / (double)(border.width() * border.height());
        if (score > best){
            second = best;
            best = score;
            row = (int)c + 1;
        }else if (score > second){
            second = score;
        }
    }
    return best >= 0.15 && best - second >= 0.10 ? row : 0;
}


BagCursorWatcher::BagCursorWatcher(Color color, std::chrono::milliseconds duration)
    : BagCursorDetector(color)
    , VisualInferenceCallback("BagCursorWatcher")
    , m_duration(duration)
{}
void BagCursorWatcher::make_overlays(VideoOverlaySet& items) const{
    BagCursorDetector::make_overlays(items);
}
bool BagCursorWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    int detected = detect(frame);
    if (detected != m_current){
        m_current = detected;
        m_start = timestamp;
    }
    bool steady = detected != 0 && timestamp - m_start >= m_duration;
    m_last_detected = steady ? detected : 0;
    return steady;
}



namespace{

class Test_BagDetector : public ImageUnitTest{
public:
    //  "pocket" is Unknown for images without the bag.
    Test_BagDetector(const std::string& image, BagPocket pocket, int row)
        : ImageUnitTest("PokemonBDSP::BagDetector - " + image, {image})
        , m_pocket(pocket)
        , m_row(row)
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            bool open = BagDetector().detect(scaled);
            BagPocket pocket = BagPocketDetector().detect(scaled);
            int row = BagCursorDetector().detect(scaled);
            bool expected_open = m_pocket != BagPocket::Unknown;
            if (open != expected_open || pocket != m_pocket || row != m_row){
                return std::format(
                    "At {}px: expected open/pocket/row {}/{}/{}, read {}/{}/{}.", width,
                    expected_open, (int)m_pocket, m_row, open, (int)pocket, row
                );
            }
        }
        return true;
    }

private:
    BagPocket m_pocket;
    int m_row;
};


//  Feeds the watchers a changing screen.
class Test_BagWatchers : public ImageUnitTest{
public:
    Test_BagWatchers()
        : ImageUnitTest(
            "PokemonBDSP::BagWatchers - Steady",
            {
                "PokemonBDSP/BagDetector/Medicine_Row1.png",
                "PokemonBDSP/BagDetector/Balls_Row6.png",
                "PokemonBDSP/BagDetector/NoBag_SpanishOverworld.png",
            }
        )
    {}

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        struct Step{
            size_t image;
            int milliseconds;
            BagPocket pocket;
            int row;
        };
        //  Moving the cursor or closing the bag starts the 200ms over.
        const Step STEPS[] = {
            {0,   0, BagPocket::Unknown,  0},
            {0, 150, BagPocket::Unknown,  0},
            {1, 200, BagPocket::Unknown,  0},
            {1, 350, BagPocket::Unknown,  0},
            {1, 400, BagPocket::Balls,    6},
            {2, 450, BagPocket::Unknown,  0},
            {2, 700, BagPocket::Unknown,  0},
            {0, 750, BagPocket::Unknown,  0},
            {0, 950, BagPocket::Medicine, 1},
        };
        BagPocketWatcher pocket;
        BagCursorWatcher cursor;
        const WallClock start = current_time();
        for (const Step& step : STEPS){
            const WallClock timestamp = start + std::chrono::milliseconds(step.milliseconds);
            bool pocket_done = pocket.process_frame(images[step.image], timestamp);
            bool cursor_done = cursor.process_frame(images[step.image], timestamp);
            if (pocket_done != (step.pocket != BagPocket::Unknown) || pocket.last_detected() != step.pocket
                || cursor_done != (step.row != 0) || cursor.last_detected() != step.row
            ){
                return std::format(
                    "At {}ms: expected pocket/row {}/{}, read {}/{} (done: {}/{}).", step.milliseconds,
                    (int)step.pocket, step.row, (int)pocket.last_detected(), cursor.last_detected(),
                    pocket_done, cursor_done
                );
            }
        }
        return true;
    }
};

}

void add_tests_BagDetector(UnitTestDatabase& database){
    const std::string folder = "PokemonBDSP/BagDetector/";
    database.add<Test_BagDetector>(folder + "Medicine_Row1.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row5.png", BagPocket::Medicine, 5);
    database.add<Test_BagDetector>(folder + "Balls_Row1.png", BagPocket::Balls, 1);
    database.add<Test_BagDetector>(folder + "Balls_Row6.png", BagPocket::Balls, 6);
    database.add<Test_BagDetector>(folder + "BattleItems_Row5.png", BagPocket::BattleItems, 5);
    database.add<Test_BagDetector>(folder + "Berries_Row2.png", BagPocket::Berries, 2);
    database.add<Test_BagDetector>(folder + "OtherItems_Row1.png", BagPocket::OtherItems, 1);
    database.add<Test_BagDetector>(folder + "OtherItems_Row7.png", BagPocket::OtherItems, 7);
    database.add<Test_BagDetector>(folder + "TMs_Row3.png", BagPocket::TMs, 3);
    database.add<Test_BagDetector>(folder + "Treasures_Row4.png", BagPocket::Treasures, 4);
    database.add<Test_BagDetector>(folder + "KeyItems_Row5.png", BagPocket::KeyItems, 5);

    //  Row 0 is for empty pockets and open item menus.
    database.add<Test_BagDetector>(folder + "Medicine_Row0_ChoosePokemon.png", BagPocket::Medicine, 0);
    database.add<Test_BagDetector>(folder + "Medicine_Row0_UseItemMenu.png", BagPocket::Medicine, 0);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Girl.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_GirlNewBadges.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Boy.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_BoyNewBadges.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_BoyOneItem.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Potion.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Spanish1.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Spanish2.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Spanish3.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row1_Spanish4.png", BagPocket::Medicine, 1);
    database.add<Test_BagDetector>(folder + "Medicine_Row2_FullRestore.png", BagPocket::Medicine, 2);
    database.add<Test_BagDetector>(folder + "Balls_Row1_Girl.png", BagPocket::Balls, 1);
    database.add<Test_BagDetector>(folder + "Balls_Row1_GirlNewBadges.png", BagPocket::Balls, 1);
    database.add<Test_BagDetector>(folder + "Balls_Row1_Boy.png", BagPocket::Balls, 1);
    database.add<Test_BagDetector>(folder + "BattleItems_Row0_BoyEmpty.png", BagPocket::BattleItems, 0);
    database.add<Test_BagDetector>(folder + "BattleItems_Row1_GirlNewBadges.png", BagPocket::BattleItems, 1);
    database.add<Test_BagDetector>(folder + "BattleItems_Row6_Girl.png", BagPocket::BattleItems, 6);
    database.add<Test_BagDetector>(folder + "Berries_Row0_BoyEmpty.png", BagPocket::Berries, 0);
    database.add<Test_BagDetector>(folder + "Berries_Row1_GirlNewBadges.png", BagPocket::Berries, 1);
    database.add<Test_BagDetector>(folder + "Berries_Row3_Girl.png", BagPocket::Berries, 3);
    database.add<Test_BagDetector>(folder + "OtherItems_Row0_BoyEmpty.png", BagPocket::OtherItems, 0);
    database.add<Test_BagDetector>(folder + "OtherItems_Row1_EscapeRope.png", BagPocket::OtherItems, 1);
    database.add<Test_BagDetector>(folder + "OtherItems_Row1_GirlNameSort.png", BagPocket::OtherItems, 1);
    database.add<Test_BagDetector>(folder + "OtherItems_Row1_GirlTypeSort.png", BagPocket::OtherItems, 1);
    database.add<Test_BagDetector>(folder + "OtherItems_Row1_BoyOneItem.png", BagPocket::OtherItems, 1);
    database.add<Test_BagDetector>(folder + "OtherItems_Row2_Girl.png", BagPocket::OtherItems, 2);
    database.add<Test_BagDetector>(folder + "OtherItems_Row2_GirlNameSort.png", BagPocket::OtherItems, 2);
    database.add<Test_BagDetector>(folder + "OtherItems_Row2_GirlScrolled.png", BagPocket::OtherItems, 2);
    database.add<Test_BagDetector>(folder + "OtherItems_Row6_GirlNameSort.png", BagPocket::OtherItems, 6);
    database.add<Test_BagDetector>(folder + "OtherItems_Row6_GirlScrolled.png", BagPocket::OtherItems, 6);
    database.add<Test_BagDetector>(folder + "TMs_Row1_Girl.png", BagPocket::TMs, 1);
    database.add<Test_BagDetector>(folder + "TMs_Row1_GirlNewBadges.png", BagPocket::TMs, 1);
    database.add<Test_BagDetector>(folder + "TMs_Row1_Boy.png", BagPocket::TMs, 1);
    database.add<Test_BagDetector>(folder + "Treasures_Row0_BoyEmpty.png", BagPocket::Treasures, 0);
    database.add<Test_BagDetector>(folder + "Treasures_Row1_Girl.png", BagPocket::Treasures, 1);
    database.add<Test_BagDetector>(folder + "Treasures_Row1_GirlNewBadges.png", BagPocket::Treasures, 1);
    database.add<Test_BagDetector>(folder + "KeyItems_Row1_Girl.png", BagPocket::KeyItems, 1);
    database.add<Test_BagDetector>(folder + "KeyItems_Row1_GirlNewBadges.png", BagPocket::KeyItems, 1);
    database.add<Test_BagDetector>(folder + "KeyItems_Row1_Boy.png", BagPocket::KeyItems, 1);
    database.add<Test_BagDetector>(folder + "NoBag_DoubleBattle.png", BagPocket::Unknown, 0);
    database.add<Test_BagDetector>(folder + "NoBag_SpanishMainMenu.png", BagPocket::Unknown, 0);
    database.add<Test_BagDetector>(folder + "NoBag_SpanishOptions.png", BagPocket::Unknown, 0);
    database.add<Test_BagDetector>(folder + "NoBag_SpanishOverworld.png", BagPocket::Unknown, 0);

    database.add<Test_BagDetector>("PokemonBDSP/MenuDetector/NotMenu_Bag.png", BagPocket::OtherItems, 1);

    //  Screens without the bag, from the other detectors' tests.
    for (const char* image : {"MenuDetector/Bag_6_01.png", "MenuDetector/Bag_8_01.png", "MenuDetector/Home_False.png",
        "MenuDetector/NotMenu_Battle.png", "MenuDetector/OverworldSandgemMart_False.png",
        "ItemWheelDetector/PokeMart_True.png", "SummaryReader/Page1/magby_eng.png"}){
        database.add<Test_BagDetector>(std::string("PokemonBDSP/") + image, BagPocket::Unknown, 0);
    }

    database.add<Test_BagWatchers>();
}


}
}
}
