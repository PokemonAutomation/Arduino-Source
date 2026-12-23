/*  Battle Menu Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <array>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleMenuDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  A button is purple. The one with the cursor is lime.
enum class ButtonState{
    NOT_FOUND,
    NORMAL,
    SELECTED,
};

ButtonState read_button_color(const ImageViewRGB32& screen, const ImageFloatBox& box, double max_stddev){
    const ImageStats stats = image_stats(extract_box_reference(screen, box));
    if (stats.average.sum() < 200){
        return ButtonState::NOT_FOUND;
    }
    if (is_solid(stats, {0.41, 0.50, 0.09}, 0.20, max_stddev)){
        return ButtonState::SELECTED;
    }
    if (is_solid(stats, {0.26, 0.16, 0.58}, 0.20, max_stddev)){
        return ButtonState::NORMAL;
    }
    return ButtonState::NOT_FOUND;
}


constexpr size_t BATTLE_COMMANDS = 2;

//  Around the drawing in the button. The button with the cursor pulses: it gets up to 20% smaller.
//  These places are always inside of the button and outside of the drawing.
std::array<ImageFloatBox, 3> command_boxes(size_t command){
    auto box = [](double center_x, double center_y){
        return ImageFloatBox((center_x - 5) / 1920, (center_y - 5) / 1080, 10. / 1920, 10. / 1080);
    };
    if (command == 0){
        const double X = 1782;
        const double Y = 718;
        return {box(X - 22, Y - 57), box(X - 56, Y - 26), box(X + 56, Y + 15)};
    }else{
        const double X = 1693;
        const double Y = 934;
        return {box(X + 23, Y - 58), box(X + 28, Y - 15), box(X + 50, Y + 14)};
    }
}

ButtonState read_command_button(const ImageViewRGB32& screen, size_t command){
    ButtonState state = ButtonState::NOT_FOUND;
    for (const ImageFloatBox& box : command_boxes(command)){
        const ButtonState current = read_button_color(screen, box, 60);
        if (current == ButtonState::NOT_FOUND || (state != ButtonState::NOT_FOUND && current != state)){
            return ButtonState::NOT_FOUND;
        }
        state = current;
    }
    return state;
}


constexpr size_t MOVE_SLOTS = 4;
constexpr double MOVE_PITCH = 129;

//  The edge of the button, above and below the dark area with the name of the move.
std::array<ImageFloatBox, 2> move_edge_boxes(size_t slot){
    const double y = 538 + MOVE_PITCH * slot;
    return {
        ImageFloatBox(1550. / 1920, (y + 13) / 1080, 200. / 1920, 7. / 1080),
        ImageFloatBox(1855. / 1920, (y + 30) / 1080, 10. / 1920, 20. / 1080),
    };
}
//  The dark area with the name of the move, to the right of the name.
ImageFloatBox move_name_box(size_t slot){
    const double y = 538 + MOVE_PITCH * slot;
    return ImageFloatBox(1740. / 1920, (y + 35) / 1080, 25. / 1920, 25. / 1080);
}

ButtonState read_move_button(const ImageViewRGB32& screen, size_t slot){
    ButtonState state = ButtonState::NOT_FOUND;
    for (const ImageFloatBox& box : move_edge_boxes(slot)){
        const ButtonState current = read_button_color(screen, box, 70);
        if (current == ButtonState::NOT_FOUND || (state != ButtonState::NOT_FOUND && current != state)){
            return ButtonState::NOT_FOUND;
        }
        state = current;
    }
    if (image_average(extract_box_reference(screen, move_name_box(slot))).sum() > 200){
        return ButtonState::NOT_FOUND;
    }
    return state;
}

}



void BattleCommandDetector::make_overlays(VideoOverlaySet& items) const{
    for (size_t command = 0; command < BATTLE_COMMANDS; command++){
        for (const ImageFloatBox& box : command_boxes(command)){
            items.add(COLOR_RED, box);
        }
    }
}
bool BattleCommandDetector::detect(const ImageViewRGB32& screen){
    m_selected = Selected::NONE;
    const ButtonState fight = read_command_button(screen, 0);
    const ButtonState pokemon = read_command_button(screen, 1);
    if (fight == ButtonState::SELECTED && pokemon == ButtonState::NORMAL){
        m_selected = Selected::FIGHT;
    }else if (fight == ButtonState::NORMAL && pokemon == ButtonState::SELECTED){
        m_selected = Selected::POKEMON;
    }
    return m_selected != Selected::NONE;
}


void BattleMoveSelectDetector::make_overlays(VideoOverlaySet& items) const{
    for (size_t slot = 0; slot < MOVE_SLOTS; slot++){
        for (const ImageFloatBox& box : move_edge_boxes(slot)){
            items.add(COLOR_RED, box);
        }
        items.add(COLOR_RED, move_name_box(slot));
    }
}
bool BattleMoveSelectDetector::detect(const ImageViewRGB32& screen){
    //  A Pokemon can have fewer than 4 moves. So it is enough to find the one with the cursor.
    m_selected = -1;
    for (size_t slot = 0; slot < MOVE_SLOTS; slot++){
        if (read_move_button(screen, slot) != ButtonState::SELECTED){
            continue;
        }
        if (m_selected >= 0){
            m_selected = -1;
            return false;
        }
        m_selected = (int)slot;
    }
    return m_selected >= 0;
}


void BattleTurnDetector::make_overlays(VideoOverlaySet& items) const{
    m_command.make_overlays(items);
    m_move_select.make_overlays(items);
}
bool BattleTurnDetector::detect(const ImageViewRGB32& screen){
    const bool command = m_command.detect(screen);
    const bool move_select = m_move_select.detect(screen);
    return command || move_select;
}



class Test_BattleMenuDetector : public ImageUnitTest{
public:
    //  `move`: the selected move, or -1 if this isn't the list of moves.
    Test_BattleMenuDetector(const std::string& image, BattleCommandDetector::Selected command, int move)
        : ImageUnitTest("PokemonChampions::BattleMenuDetector - " + image, {image})
        , m_command(command)
        , m_move(move)
    {}

private:
    UnitTestResult run_on_images(
        Logger&, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        BattleTurnDetector detector;
        const bool detected = detector.detect(images[0]);
        if (detector.command().selected() != m_command){
            return "Wrong command: expected " + std::to_string((int)m_command) +
                ", received " + std::to_string((int)detector.command().selected());
        }
        if (detector.move_select().selected() != m_move){
            return "Wrong move: expected " + std::to_string(m_move) +
                ", received " + std::to_string(detector.move_select().selected());
        }
        return detected == (m_command != BattleCommandDetector::Selected::NONE || m_move >= 0);
    }

    const BattleCommandDetector::Selected m_command;
    const int m_move;
};

void add_tests_BattleMenuDetector(UnitTestDatabase& database){
    using Selected = BattleCommandDetector::Selected;
    auto add = [&](const std::string& image, Selected command, int move){
        database.add<Test_BattleMenuDetector>("PokemonChampions/" + image, command, move);
    };
    add("Battle/Doubles_1.png", Selected::FIGHT, -1);
    add("Battle/Doubles_2.png", Selected::NONE, -1);
    add("Battle/Doubles_3.png", Selected::POKEMON, -1);
    add("Battle/Singles_1.png", Selected::FIGHT, -1);
    add("Battle/Singles_2.png", Selected::FIGHT, -1);
    add("Battle/Singles_3.png", Selected::FIGHT, -1);
    add("Battle/Singles_4.png", Selected::FIGHT, -1);
    add("Battle/Singles_5.png", Selected::NONE, 2);
    add("Battle/Singles_6.png", Selected::NONE, 0);
    add("Battle/Text_English_1.png", Selected::NONE, -1);
    add("TeamPreviewReader/RankedDoubles_1.png", Selected::NONE, -1);
    add("TeamPreviewReader/RankedSingles_1.png", Selected::NONE, -1);
}


}
}
}
