/*  Battle HUD Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleHudReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  The sum of red, green and blue of a plate is at least around 120, even behind a dialog on a dark
//  capture card. Anything darker than this is too dark to tell its color.
constexpr double MIN_PLATE_BRIGHTNESS = 60;


ImageViewRGB32 extract_plate(const ImageViewRGB32& screen, BattleSlot slot){
    return extract_box_reference(screen, battle_plate_box(slot));
}


enum class PlateState{
    NOT_FOUND,
    NORMAL,
    SELECTING,
};

//  The plate is purple for you and pink for the opponent. It is gray if the Pokemon fainted. Between its
//  white outline and this color, there is a dark line. While you choose what the Pokemon does, there is a
//  lime ring on the outline.
PlateState detect_plate(const ImageViewRGB32& plate, bool own){
    //  Horizontal strips without the sprite, the name and the icons.
    auto extract_strip = [&](double y, double height){
        return extract_box_reference(plate, ImageFloatBox(0.4054, y, 0.4054, height));
    };
    auto strip = [&](double y, double height){
        return image_stats(extract_strip(y, height));
    };

    const FloatPixel top_color      = own ? FloatPixel{0.27, 0.26, 0.47} : FloatPixel{0.54, 0.17, 0.29};
    const FloatPixel bottom_color   = own ? FloatPixel{0.25, 0.245, 0.505} : FloatPixel{0.62, 0.10, 0.28};
    const FloatPixel FAINTED_COLOR{0.30, 0.34, 0.36};
    const ImageStats top = strip(0.2143, 0.0298);
    const ImageStats bottom = strip(0.4524, 0.0298);
    if (top.average.sum() < MIN_PLATE_BRIGHTNESS || bottom.average.sum() < MIN_PLATE_BRIGHTNESS){
        return PlateState::NOT_FOUND;
    }

    //  The plates have a gradient. This is a bit above what the test images have on all capture cards.
    const double MAX_TOP_STDDEV = 100;
    const double MAX_BOTTOM_STDDEV = 120;
    //  A capture card with a high contrast makes the bottom of your plate almost pure blue.
    const double max_bottom_distance = own ? 0.27 : 0.17;
    const bool alive =
        is_solid(top, top_color, 0.19, MAX_TOP_STDDEV) &&
        is_solid(bottom, bottom_color, max_bottom_distance, MAX_BOTTOM_STDDEV);
    const bool fainted =
        is_solid(top, FAINTED_COLOR, 0.08, MAX_TOP_STDDEV) &&
        is_solid(bottom, FAINTED_COLOR, 0.06, MAX_BOTTOM_STDDEV);
    if (!alive && !fainted){
        return PlateState::NOT_FOUND;
    }

    //  These are thin, and capture cards can move them a little. So look for them around where they are.
    auto brightest_row = [&](double y, double height){
        const ImageViewRGB32 rows = extract_strip(y, height);
        ImageStats best;
        for (size_t row = 0; row < rows.height(); row++){
            const ImageStats current = image_stats(rows.sub_image(0, row, rows.width(), 1));
            if (row == 0 || current.average.sum() > best.average.sum()){
                best = current;
            }
        }
        return best;
    };
    const ImageStats top_outline = brightest_row(0.1310, 0.0357);
    const ImageStats top_line = strip(0.1726, 0.0119);
    const ImageStats bottom_line = strip(0.5060, 0.0119);
    const ImageStats bottom_outline = brightest_row(0.5238, 0.0357);

    const FloatPixel WHITE{0.32, 0.31, 0.37};
    if (is_solid(top_outline, WHITE, 0.08, 45) &&
        is_solid(bottom_outline, WHITE, 0.08, 45) &&
        top_outline.average.sum() > 1.5 * top_line.average.sum() &&
        bottom_outline.average.sum() > 1.5 * bottom_line.average.sum() &&
        //  The top line is also darker than the plate. The beams of a stadium can look like the rest.
        top_line.average.sum() < 0.7 * top.average.sum()
    ){
        return PlateState::NORMAL;
    }

    //  The inside of the ring is white, and it covers the dark line.
    //  Capture cards show the lime between pale (0.36, 0.46, 0.18) and saturated (0.37, 0.63, 0.00).
    //  This is in the middle, so that gray is far from it.
    const FloatPixel LIME{0.39, 0.54, 0.07};
    const ImageStats bottom_ring = strip(0.5000, 0.0119);
    if (own &&
        is_solid(strip(0.1310, 0.0179), LIME, 0.13, 125) &&
        is_solid(strip(0.5298, 0.0179), LIME, 0.13, 125) &&
        is_solid(bottom_ring, {0.33, 0.34, 0.33}, 0.05, 50) &&
        bottom_ring.average.sum() > 1.5 * bottom.average.sum()
    ){
        return PlateState::SELECTING;
    }

    return PlateState::NOT_FOUND;
}

}


bool is_slot_used(BattleSlot slot, BattleFormat format){
    return format != BattleFormat::SINGLES || slot == BattleSlot::OWN_LEFT || slot == BattleSlot::OPPONENT_RIGHT;
}

const std::string& battle_slot_name(BattleSlot slot){
    static const std::array<std::string, 4> NAMES{
        "Your left Pokemon",
        "Your right Pokemon",
        "Opponent's left Pokemon",
        "Opponent's right Pokemon",
    };
    return NAMES[(size_t)slot];
}


ImageFloatBox battle_plate_box(BattleSlot slot){
    static const std::array<ImageFloatBox, 4> BOXES{{
        {0.0125, 0.8306, 0.23125, 0.1556},
        {0.21875, 0.8306, 0.23125, 0.1556},
        {0.55625, 0.0139, 0.23125, 0.1556},
        {0.7625, 0.0139, 0.23125, 0.1556},
    }};
    return BOXES[(size_t)slot];
}

bool detect_battle_plate(const ImageViewRGB32& screen, BattleSlot slot){
    if (!screen){
        return false;
    }
    return detect_plate(extract_plate(screen, slot), is_own_slot(slot)) != PlateState::NOT_FOUND;
}

bool detect_battle_menu(const ImageViewRGB32& screen){
    if (!screen){
        return false;
    }
    return detect_plate(extract_plate(screen, BattleSlot::OWN_LEFT), true) == PlateState::SELECTING ||
        detect_plate(extract_plate(screen, BattleSlot::OWN_RIGHT), true) == PlateState::SELECTING;
}

void make_battle_hud_overlays(VideoOverlaySet& items, BattleFormat format){
    for (BattleSlot slot : ALL_BATTLE_SLOTS){
        if (is_slot_used(slot, format)){
            items.add(is_own_slot(slot) ? COLOR_BLUE : COLOR_RED, battle_plate_box(slot));
        }
    }
}



class Test_BattlePlateDetector : public ImageUnitTest{
public:
    //  `plates`: is there a plate in each slot?
    Test_BattlePlateDetector(const std::string& image, std::array<bool, 4> plates, bool menu)
        : ImageUnitTest("PokemonChampions::BattlePlateDetector - " + image, {image})
        , m_plates(plates)
        , m_menu(menu)
    {}

private:
    UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        for (BattleSlot slot : ALL_BATTLE_SLOTS){
            const bool expected = m_plates[(size_t)slot];
            if (detect_battle_plate(images[0], slot) != expected){
                return battle_slot_name(slot) + (expected ? ": The plate isn't detected." : ": There is no plate.");
            }
        }
        if (detect_battle_menu(images[0]) != m_menu){
            return m_menu ? "The menu isn't detected." : "There is no menu.";
        }
        return true;
    }

    const std::array<bool, 4> m_plates;
    const bool m_menu;
};

void add_tests_BattleHudReader(UnitTestDatabase& database){
    auto add = [&](const std::string& image, std::array<bool, 4> plates, bool menu){
        database.add<Test_BattlePlateDetector>("PokemonChampions/" + image, plates, menu);
    };
    add("Battle/Doubles_1.png", {true, true, true, true}, true);
    add("Battle/Doubles_2.png", {true, true, true, true}, false);
    add("Battle/Doubles_3.png", {false, true, false, false}, false);
    add("Battle/Doubles_4.png", {true, true, true, true}, true);
    add("Battle/Doubles_5.png", {false, true, false, true}, false);
    add("Battle/Doubles_6.png", {false, true, false, false}, false);
    add("Battle/Doubles_7.png", {true, true, true, true}, true);
    add("Battle/Doubles_8.png", {true, true, true, true}, true);
    add("Battle/Doubles_9.png", {false, false, false, false}, false);
    add("Battle/Doubles_10.png", {true, true, true, true}, true);
    //  The background of a Mega Evolution has the colors of a plate.
    add("Battle/Doubles_11.png", {false, false, false, false}, false);
    add("Battle/Singles_1.png", {true, false, false, true}, true);
    add("Battle/Singles_2.png", {true, false, false, true}, true);
    add("Battle/Singles_3.png", {true, false, false, true}, true);
    add("Battle/Singles_4.png", {false, false, false, true}, false);
    add("Battle/Singles_5.png", {true, false, false, true}, true);
    add("Battle/Singles_6.png", {true, false, false, true}, true);
    add("Battle/Singles_7.png", {true, false, false, false}, false);
    add("Battle/Singles_9.png", {false, false, false, true}, false);
    add("Battle/Singles_10.png", {false, false, false, true}, false);
    add("Battle/Singles_11.png", {false, false, false, true}, false);
    //  The plates are dark behind the dialog to forfeit.
    add("Battle/Dialog_English_1.png", {true, false, false, true}, true);
    add("Battle/Text_English_3.png", {true, false, false, false}, false);
    add("Battle/Popup_English_2.png", {false, false, false, true}, false);
    add("TeamPreviewReader/RankedDoubles_1.png", {false, false, false, false}, false);
    add("TeamPreviewReader/RankedSingles_1.png", {false, false, false, false}, false);
}


}
}
}
