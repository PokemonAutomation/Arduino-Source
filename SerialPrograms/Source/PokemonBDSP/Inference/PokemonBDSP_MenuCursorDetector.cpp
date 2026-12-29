/*  Menu Cursor Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP_MenuCursorDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The menu gains icons as the story goes on.
//  Options moves as story features unlock. Mystery Gift follows Options.
//  Row count - 2 has count valid entries; the zero-filled entries after them are unused.
static constexpr MenuCursorPosition LAYOUTS[7][8] = {
    {MenuCursorPosition::BAG, MenuCursorPosition::OPTIONS},
    {MenuCursorPosition::POKEMON, MenuCursorPosition::BAG, MenuCursorPosition::OPTIONS},
    {MenuCursorPosition::POKEDEX, MenuCursorPosition::POKEMON, MenuCursorPosition::BAG, MenuCursorPosition::OPTIONS},
    {MenuCursorPosition::POKEDEX, MenuCursorPosition::POKEMON, MenuCursorPosition::BAG, MenuCursorPosition::CARD,
        MenuCursorPosition::OPTIONS},
    {MenuCursorPosition::POKEDEX, MenuCursorPosition::POKEMON, MenuCursorPosition::BAG, MenuCursorPosition::CARD,
        MenuCursorPosition::MAP, MenuCursorPosition::OPTIONS},
    {MenuCursorPosition::POKEDEX, MenuCursorPosition::POKEMON, MenuCursorPosition::BAG, MenuCursorPosition::CARD,
        MenuCursorPosition::MAP, MenuCursorPosition::CAPSULES, MenuCursorPosition::OPTIONS},
    {MenuCursorPosition::POKEDEX, MenuCursorPosition::POKEMON, MenuCursorPosition::BAG, MenuCursorPosition::CARD,
        MenuCursorPosition::MAP, MenuCursorPosition::CAPSULES, MenuCursorPosition::OPTIONS, MenuCursorPosition::MYSTERYGIFT},
};


std::string menu_cursor_to_string(MenuCursorPosition pos){
    switch (pos){
    case MenuCursorPosition::POKEDEX:
        return "POKEDEX";
    case MenuCursorPosition::POKEMON:
        return "POKEMON";
    case MenuCursorPosition::BAG:
        return "BAG";
    case MenuCursorPosition::CARD:
        return "CARD";
    case MenuCursorPosition::OPTIONS:
        return "OPTIONS";
    case MenuCursorPosition::MAP:
        return "MAP";
    case MenuCursorPosition::CAPSULES:
        return "CAPSULES";
    case MenuCursorPosition::MYSTERYGIFT:
        return "MYSTERYGIFT";
    default:
        return "UNKNOWN";
    }
}

int menu_cursor_slot(MenuCursorPosition item, int icon_count){
    if (icon_count < 2 || icon_count > 8){
        return -1;
    }
    for (int slot = 0; slot < icon_count; slot++){
        if (LAYOUTS[icon_count - 2][slot] == item){
            return slot;
        }
    }
    return -1;
}


MenuCursorDetector::MenuCursorDetector(Color color)
    : m_color(color)
{
    for (int i = 0; i < 8; i++){
        IconBoxes& boxes = m_icons[i];
        boxes.icon = ImageFloatBox(0.180 + 0.1675 * (i % 4), 0.115 + 0.249 * (i / 4), 0.135, 0.195);
        const double x = boxes.icon.x;
        const double y = boxes.icon.y;
        boxes.right = ImageFloatBox(x + 0.128, y + 0.050, 0.002, 0.090);
        boxes.right_inside = ImageFloatBox(x + 0.115, y + 0.050, 0.002, 0.090);
        boxes.bottom = ImageFloatBox(x + 0.040, y + 0.1805, 0.062, 0.003);
        boxes.bottom_inside = ImageFloatBox(x + 0.040, y + 0.1635, 0.062, 0.003);
    }
}

void MenuCursorDetector::make_overlays(VideoOverlaySet& items) const{
    for (const IconBoxes& boxes : m_icons){
        items.add(m_color, boxes.icon);
        items.add(m_color, boxes.right);
        items.add(m_color, boxes.right_inside);
        items.add(m_color, boxes.bottom);
        items.add(m_color, boxes.bottom_inside);
    }
}

//  After confirming the X menu, count the visible icons in the default layout.
//  The selected icon has a white border: require both its right and bottom edges
//  to have a higher average RGB sum than the nearby inner fill. Map one unique
//  selection to the unlocked layout; return UNKNOWN for missing or ambiguous selections.
MenuCursorPosition MenuCursorDetector::detect(const ImageViewRGB32& screen, int* icon_count) const{
    if (icon_count != nullptr){
        *icon_count = 0;
    }
    MenuDetector menu;
    if (!screen || screen.width() < 640 || screen.height() < 360 || !menu.detect(screen)){
        return MenuCursorPosition::UNKNOWN;
    }

    int count = 0;
    int selected = -1;
    bool empty_seen = false;
    for (int i = 0; i < 8; i++){
        const IconBoxes& boxes = m_icons[i];
        const double x = boxes.icon.x;
        const double y = boxes.icon.y;
        const ImageStats interior = image_stats(extract_box_reference(screen,
            ImageFloatBox(x + 0.020, y + 0.025, 0.095, 0.140)));
        if (interior.stddev.sum() < 25){
            empty_seen = true;
            continue;
        }
        //  Default layouts have no gaps. Do not infer a layout from an obscured menu.
        if (empty_seen){
            return MenuCursorPosition::UNKNOWN;
        }
        count++;

        //  Compare each border with nearby icon fill. Averaging RGB gives equal-weight
        //  grayscale brightness without requiring an absolute white or black value.
        //  Use right and bottom edges to avoid the NEW tags and most icon artwork.
        const double right = image_stats(extract_box_reference(screen,
            boxes.right)).average.sum();
        const double right_inside = image_stats(extract_box_reference(screen,
            boxes.right_inside)).average.sum();
        const double bottom = image_stats(extract_box_reference(screen,
            boxes.bottom)).average.sum();
        const double bottom_inside = image_stats(extract_box_reference(screen,
            boxes.bottom_inside)).average.sum();
        //  36 summed RGB units equals 12 units of average grayscale brightness.
        constexpr double SELECTION_BORDER_DELTA = 3 * 12;
        if (right - right_inside > SELECTION_BORDER_DELTA && bottom - bottom_inside > SELECTION_BORDER_DELTA){
            if (selected >= 0){
                return MenuCursorPosition::UNKNOWN;
            }
            selected = i;
        }
    }
    if (selected < 0 || count < 2){
        return MenuCursorPosition::UNKNOWN;
    }

    // The gap check and selection checks above ensure 0 <= selected < count (2-8).
    if (icon_count != nullptr){
        *icon_count = count;
    }
    return LAYOUTS[count - 2][selected];
}


MenuCursorWatcher::MenuCursorWatcher(Color color, std::chrono::milliseconds duration)
    : MenuCursorDetector(color)
    , VisualInferenceCallback("MenuCursorWatcher")
    , m_duration(duration)
{}
void MenuCursorWatcher::make_overlays(VideoOverlaySet& items) const{
    MenuCursorDetector::make_overlays(items);
}
bool MenuCursorWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    int count = 0;
    MenuCursorPosition detected = detect(frame, &count);
    if (detected != m_current || count != m_current_icon_count){
        m_current = detected;
        m_current_icon_count = count;
        m_start = timestamp;
    }
    bool steady = detected != MenuCursorPosition::UNKNOWN && timestamp - m_start >= m_duration;
    m_last_detected = steady ? detected : MenuCursorPosition::UNKNOWN;
    m_last_icon_count = steady ? count : 0;
    return steady;
}


namespace{

class Test_MenuCursorSlot : public UnitTest{
public:
    Test_MenuCursorSlot()
        : UnitTest("PokemonBDSP::menu_cursor_slot")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        using P = MenuCursorPosition;
        struct Case{
            MenuCursorPosition item;
            int icon_count;
            int slot;
        };
        const Case CASES[] = {
            {P::BAG,         2,  0},
            {P::OPTIONS,     2,  1},
            {P::BAG,         3,  1},
            {P::OPTIONS,     4,  3},
            {P::BAG,         5,  2},
            {P::OPTIONS,     5,  4},
            {P::MAP,         6,  4},
            {P::OPTIONS,     6,  5},
            {P::CAPSULES,    7,  5},
            {P::OPTIONS,     7,  6},
            {P::POKEDEX,     8,  0},
            {P::OPTIONS,     8,  6},
            {P::MYSTERYGIFT, 8,  7},
            //  Not in the menu yet.
            {P::POKEDEX,     2, -1},
            {P::POKEDEX,     3, -1},
            {P::CARD,        4, -1},
            {P::MAP,         5, -1},
            {P::MYSTERYGIFT, 6, -1},
            {P::MYSTERYGIFT, 7, -1},
            {P::UNKNOWN,     8, -1},
            //  Not a menu.
            {P::BAG,         0, -1},
            {P::BAG,         9, -1},
        };
        for (const Case& test : CASES){
            int slot = menu_cursor_slot(test.item, test.icon_count);
            if (slot != test.slot){
                return std::format("{} with {} icons: expected slot {}, got {}.",
                    menu_cursor_to_string(test.item), test.icon_count, test.slot, slot);
            }
        }
        return true;
    }
};


class Test_MenuCursorDetector : public ImageUnitTest{
public:
    Test_MenuCursorDetector(const std::string& image, MenuCursorPosition expected, int count)
        : ImageUnitTest("PokemonBDSP::MenuCursorDetector - " + image, {image})
        , m_expected(expected)
        , m_count(count)
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            MenuCursorDetector detector;
            int count = -1;
            const MenuCursorPosition actual = detector.detect(scaled, &count);
            if (actual != m_expected || count != m_count){
                return std::format("At {}px: expected {} / {} icons, read {} / {} icons.", width,
                    menu_cursor_to_string(m_expected), m_count, menu_cursor_to_string(actual), count);
            }
        }
        return true;
    }

private:
    MenuCursorPosition m_expected;
    int m_count;
};


//  Feeds the watcher a changing screen.
class Test_MenuCursorWatcher : public ImageUnitTest{
public:
    Test_MenuCursorWatcher()
        : ImageUnitTest(
            "PokemonBDSP::MenuCursorWatcher - Steady",
            {
                "PokemonBDSP/MenuDetector/Bag_6_01.png",
                "PokemonBDSP/MenuDetector/Options_8_01.png",
                "PokemonBDSP/MenuDetector/Home_False.png",
            }
        )
    {}

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        using P = MenuCursorPosition;
        struct Step{
            size_t image;
            int milliseconds;
            MenuCursorPosition position;
            int count;
        };
        //  Moving the cursor or closing the menu starts the 200ms over.
        const Step STEPS[] = {
            {0,   0, P::UNKNOWN, 0},
            {0, 150, P::UNKNOWN, 0},
            {1, 200, P::UNKNOWN, 0},
            {1, 350, P::UNKNOWN, 0},
            {1, 400, P::OPTIONS, 8},
            {2, 450, P::UNKNOWN, 0},
            {2, 700, P::UNKNOWN, 0},
            {0, 750, P::UNKNOWN, 0},
            {0, 950, P::BAG,     6},
        };
        MenuCursorWatcher watcher;
        const WallClock start = current_time();
        for (const Step& step : STEPS){
            bool done = watcher.process_frame(images[step.image], start + std::chrono::milliseconds(step.milliseconds));
            if (done != (step.position != P::UNKNOWN)
                || watcher.last_detected() != step.position || watcher.icon_count() != step.count
            ){
                return std::format(
                    "At {}ms: expected {} / {} icons, read {} / {} icons (done: {}).", step.milliseconds,
                    menu_cursor_to_string(step.position), step.count,
                    menu_cursor_to_string(watcher.last_detected()), watcher.icon_count(), done
                );
            }
        }
        return true;
    }
};

}

void add_tests_MenuCursorDetector(UnitTestDatabase& database){
    using P = MenuCursorPosition;
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/NewGameBagOptions_True.png", P::BAG, 2);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/JubilifeTownMapNew_True.png", P::BAG, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/FloaromaMenuThreeNew_True.png", P::BAG, 7);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_4.png", P::OPTIONS, 4);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_6.png", P::POKEMON, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Capsules_8.png", P::CAPSULES, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_6.png", P::BAG, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_06.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_08.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_07.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_6_01.png", P::BAG, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_6_02.png", P::BAG, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_6_03.png", P::BAG, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_6_04.png", P::BAG, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_6_01.png", P::OPTIONS, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_6_02.png", P::OPTIONS, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_6_03.png", P::OPTIONS, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_6_04.png", P::OPTIONS, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokedex_6_01.png", P::POKEDEX, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokedex_6_02.png", P::POKEDEX, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokedex_6_03.png", P::POKEDEX, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_6_01.png", P::POKEMON, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_6_02.png", P::POKEMON, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_6_03.png", P::POKEMON, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_6_04.png", P::POKEMON, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TownMap_6_01.png", P::MAP, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TownMap_6_02.png", P::MAP, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TownMap_6_03.png", P::MAP, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TownMap_6_04.png", P::MAP, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TownMap_6_05.png", P::MAP, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_01.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_02.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_03.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_04.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/TrainerCard_6_05.png", P::CARD, 6);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_2.png", P::BAG, 2);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_2.png", P::OPTIONS, 2);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_3.png", P::POKEMON, 3);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_3.png", P::BAG, 3);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_3.png", P::OPTIONS, 3);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/BagDetector/NoBag_SpanishMainMenu.png", P::BAG, 5);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokedex_8_01.png", P::POKEDEX, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokedex_8_02.png", P::POKEDEX, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_8_01.png", P::POKEMON, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Pokemon_8_02.png", P::POKEMON, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_8_01.png", P::BAG, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Bag_8_02.png", P::BAG, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Trainer-Card_8_01.png", P::CARD, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Trainer-Card_8_02.png", P::CARD, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Town-Map_8_01.png", P::MAP, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Town-Map_8_02.png", P::MAP, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Ball-Capsule_8_01.png", P::CAPSULES, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Ball-Capsule_8_02.png", P::CAPSULES, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_8_01.png", P::OPTIONS, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Options_8_02.png", P::OPTIONS, 8);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/SelectionAnimation.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Synthetic_Ambiguous.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Synthetic_NoSelection.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/NotMenu_Bag.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/NotMenu_Battle.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Synthetic_Black.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Synthetic_White.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/Home_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/OverworldSandgemMart_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/OverworldOreburghMine_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/IntroDialog_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/IntroBarry_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/FloaromaOldManDialog_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/MenuDetector/FloaromaCloudShadows_False.png", P::UNKNOWN, 0);
    database.add<Test_MenuCursorDetector>("PokemonBDSP/BagDetector/NoBag_SpanishOptions.png", P::UNKNOWN, 0);

    database.add<Test_MenuCursorWatcher>();
    database.add<Test_MenuCursorSlot>();
}

}
}
}
