/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleTextReader.h"
#include "PokemonChampions_RequiredSwitchDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  How to tell the text from what is behind it. A text box has two lines.
struct TextLayout{
    //  The text starts at most this far from the left edge of the box. Relative to the width of the box.
    double max_margin;
    //  Anything this far from the last letter isn't a part of the text. The widest space is the Japanese
    //  one, which is as wide as a letter. Relative to the width of the box.
    double max_gap;
    //  How much of each line is white, at least.
    double min_white;
};
constexpr TextLayout MESSAGE_LAYOUT{
    .max_margin = 0.0348,
    .max_gap = 0.0539,
    .min_white = 0.0007,
};

//  Each column of a line has a few pixels of text at most. A bright background has more.
constexpr double MAX_TEXT_DENSITY = 0.25;

//  These are relative to the height of a line.
//  Anything this far from the white pixels of the letters isn't a part of them. This has to keep the
//  smooth edges of the letters, and the thin strokes of the Chinese ones.
constexpr double LETTER_MARGIN = 0.095;
//  The letters start around 0.24 below the top of a line. This leaves enough space for the accents
//  of the capital letters. Anything above this isn't a part of the text.
constexpr double MIN_LETTER_TOP = 0.095;
//  The text can touch the edge of the image. The OCR needs some space there too.
constexpr double LETTER_PADDING = 0.13;

//  If only the first line looks like a message, it has to be a whole one: the first half of a message
//  can be close to another message.
constexpr double MAX_FIRST_LINE_ERROR = 0.10;


//  Find where the text is on a line of `matrix`, the white pixels of a text box. The width is 0 if there
//  is none.
ImagePixelBox find_text_line(
    const PackedBinaryMatrix& matrix, size_t line,
    const TextLayout& layout
){
    const size_t line_height = matrix.height() / 2;
    const size_t top = line * line_height;
    const size_t bottom = top + line_height;
    const double max_margin = layout.max_margin * matrix.width();
    const double max_gap = layout.max_gap * matrix.width();
    const double min_pixels = layout.min_white * matrix.width() * line_height;

    //  The columns of the text.
    size_t start = 0;
    size_t end = 0;
    size_t pixels = 0;
    for (size_t x = 0; x < matrix.width(); x++){
        size_t column = 0;
        for (size_t y = top; y < bottom; y++){
            column += matrix.get(x, y);
        }
        if (column == 0){
            continue;
        }
        if (pixels == 0){
            if (x > max_margin){
                break;
            }
            start = x;
        }else if (x - end > max_gap){
            break;
        }
        end = x + 1;
        pixels += column;
    }

    if (pixels < min_pixels || pixels > MAX_TEXT_DENSITY * (end - start) * line_height){
        return ImagePixelBox(0, top, 0, bottom);
    }
    return ImagePixelBox(start, top, end, bottom);
}

struct BattleText{
    ImageRGB32 image;                   //  The text box.
    PackedBinaryMatrix matrix;          //  The white pixels of it.
    std::vector<ImagePixelBox> lines;   //  Empty if there is no text.
};

ImageFloatBox message_box(){
    return ImageFloatBox(0.1594, 0.7278, 0.68125, 0.1204);
}

BattleText find_message(const ImageViewRGB32& screen){
    BattleText text;
    text.image = extract_box_reference(screen, message_box()).copy();
    //  The text is white, except for "critical hit", which is yellow.
    text.matrix = compress_rgb32_to_binary_multirange(
        text.image,
        {{0xffc0c0c0, 0xffffffff}, {0xffd0d000, 0xffffff90}}
    );
    for (size_t line = 0; line < 2; line++){
        const ImagePixelBox box = find_text_line(text.matrix, line, MESSAGE_LAYOUT);
        if (box.width() == 0){
            break;
        }
        text.lines.emplace_back(box);
    }
    //  A message over the list of your Pokemon is about what you chose there, like "Garchomp is already
    //  selected.". It isn't a part of the battle, but it can be close to a message that is.
    if (!text.lines.empty() && detect_pokemon_list(screen)){
        text.lines.clear();
    }
    return text;
}

//  The image to give to the OCR for this line: a bit wider than the text, with black instead of what isn't
//  close to a letter.
//  What is behind the text can be bright enough to look like a part of it. Then the OCR thinks that the
//  line is taller than it is, and shrinks the letters until it misses some.
ImageRGB32 extract_letters(const BattleText& text, const ImagePixelBox& line){
    const size_t margin = (size_t)std::lround(LETTER_MARGIN * line.height());
    const size_t letter_top = (size_t)std::lround(MIN_LETTER_TOP * line.height());
    const size_t padding = (size_t)std::lround(LETTER_PADDING * line.height());
    ImageRGB32 ret(line.width() + 2 * padding, line.height());
    ret.fill(0xff000000);
    const size_t left = std::max((size_t)line.min_x, padding) - padding;
    const size_t right = std::min((size_t)line.max_x + padding, text.image.width());
    for (size_t y = line.min_y + letter_top; y < line.max_y; y++){
        for (size_t x = left; x < right; x++){
            if (!text.matrix.get(x, y)){
                continue;
            }
            const size_t min_x = std::max(x, left + margin) - margin;
            const size_t min_y = std::max(y, line.min_y + margin) - margin;
            const size_t max_x = std::min(x + margin + 1, right);
            const size_t max_y = std::min(y + margin + 1, (size_t)line.max_y);
            for (size_t r = min_y; r < max_y; r++){
                for (size_t c = min_x; c < max_x; c++){
                    ret.pixel(c + padding - line.min_x, r - line.min_y) = text.image.pixel(c, r);
                }
            }
        }
    }
    return ret;
}

std::optional<BattleEvent> read_message(Logger& logger, Language language, const BattleText& text){
    if (text.lines.empty()){
        return std::nullopt;
    }

    std::vector<std::string> lines;
    for (const ImagePixelBox& line : text.lines){
        lines.emplace_back(OCR::ocr_read(language, white_text_to_black(extract_letters(text, line), true)));
    }

    std::string str = lines[0];
    std::optional<BattleEvent> event;
    if (lines.size() > 1){
        str += " " + lines[1];
        event = BattleTextParser::instance().parse(language, lines[0] + "\n" + lines[1]);
    }
    if (!event){
        //  The second line can also be something bright below a message with a single line.
        event = BattleTextParser::instance().parse(language, lines[0]);
        if (event && lines.size() > 1 && event->error > MAX_FIRST_LINE_ERROR){
            event.reset();
        }
    }
    if (event){
        logger.log("Battle text: \"" + str + "\" -> " + event->to_str());
    }else{
        logger.log("Battle text: \"" + str + "\" -> Not a battle message.", LogLevel::Warning);
    }
    return event;
}

}



ImageRGB32 white_text_to_black(
    const ImageViewRGB32& image, bool allow_yellow, int min_level, int max_level
){
    const int MAX_YELLOW_DIFFERENCE = 40;   //  Between red and green.
    ImageRGB32 ret(image.width(), image.height());
    for (size_t y = 0; y < image.height(); y++){
        for (size_t x = 0; x < image.width(); x++){
            const Color color(image.pixel(x, y));
            const int red = color.red();
            const int green = color.green();
            int level = std::min(red, green);
            if (!allow_yellow || std::abs(red - green) > MAX_YELLOW_DIFFERENCE){
                level = std::min(level, (int)color.blue());
            }
            const int text = std::clamp((level - min_level) * 255 / (max_level - min_level), 0, 255);
            const uint32_t value = 255 - text;
            ret.pixel(x, y) = 0xff000000 | value << 16 | value << 8 | value;
        }
    }
    return ret;
}


std::optional<BattleEvent> read_battle_text(
    Logger& logger, Language language,
    const ImageViewRGB32& screen
){
    if (!screen){
        return std::nullopt;
    }
    return read_message(logger, language, find_message(screen));
}



class Test_BattleTextReader : public ImageUnitTest{
public:
    //  `expected`: `BattleEvent::to_str()`. Empty if there is no message.
    Test_BattleTextReader(const std::string& image, Language language, std::string expected)
        : ImageUnitTest("PokemonChampions::BattleTextReader - " + image, {image})
        , m_language(language)
        , m_expected(std::move(expected))
    {
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

private:
    UnitTestResult run_on_images(
        Logger& logger, CancellableScope&,
        const std::vector<ImageRGB32>& images
    ) const override{
        const std::optional<BattleEvent> event = read_battle_text(logger, m_language, images[0]);
        const std::string received = event ? event->to_str() : "";
        if (received != m_expected){
            return "Expected \"" + m_expected + "\", received \"" + received + "\"";
        }
        return true;
    }

    const Language m_language;
    const std::string m_expected;
};

void add_tests_BattleTextReader(UnitTestDatabase& database){
    auto add = [&](const std::string& image, Language language, std::string expected){
        database.add<Test_BattleTextReader>("PokemonChampions/" + image, language, std::move(expected));
    };
    add("Battle/Doubles_3.png", Language::English, "fainted: own heatran");
    add("Battle/Text_English_1.png", Language::English, "other (BTL_STRID_SET_Juuden_E): opponent ampharos");
    add("Battle/Text_English_2.png", Language::English, "move-used: own heatran, flash-cannon");
    add("Battle/Text_English_3.png", Language::English, "critical-hit");
    add("Battle/Text_English_4.png", Language::English, "mega-evolved: opponent ampharos, ampharos");
    add("Battle/Text_English_5.png", Language::English, "battle-ended forfeit");
    //  There is a bright Pokemon behind a long line.
    add("Battle/Text_English_6.png", Language::English, "stat-changed +2: opponent polteageist, attack, sp-atk, speed");
    add("Battle/Text_English_7.png", Language::English, "stats-reset lowered: opponent polteageist, white-herb");
    //  A Pokemon with a title.
    add("Battle/Text_English_8.png", Language::English, "sent-out: opponent gengar, opponent kangaskhan");
    add("Battle/Text_English_9.png", Language::English, "transformed: opponent ditto, own staraptor");
    //  The Trainer's name is in Japanese, which the OCR doesn't read.
    add("Battle/Text_English_10.png", Language::English, "sent-out: opponent metagross");
    add("Battle/Text_English_12.png", Language::English, "form-changed: opponent greninja");
    add("Battle/Text_English_13.png", Language::English, "items-swapped: opponent rotom");
    add("Battle/Text_English_14.png", Language::English, "item-used red-card: opponent archaludon, own golisopod");
    add("Battle/Text_English_15.png", Language::English, "stat-limit max: opponent heatran, defense");
    add("Battle/Text_English_16.png", Language::English, "hit-count: \"1\"");
    add("Battle/Text_English_17.png", Language::English, "status-inflicted freeze: own heatran");
    add("Battle/Text_English_19.png", Language::English, "battle-ended loss");
    add("Battle/Text_English_20.png", Language::English, "battle-ended win");
    add("Battle/Popup_English_1.png", Language::English, "item-revealed air-balloon: own heatran");
    add("Battle/Popup_English_2.png", Language::English, "stat-changed -1: opponent ceruledge, defense");
    add("Battle/Popup_English_3.png", Language::English, "weather-started snow");
    add("Battle/Doubles_6.png", Language::English, "damaged confusion");
    add("Battle/Doubles_1.png", Language::English, "");
    add("Battle/Singles_2.png", Language::English, "");
    //  The clock is in the text box, next to a bright Pokemon.
    add("Battle/Singles_5.png", Language::English, "");
    add("TeamPreviewReader/RankedSingles_1.png", Language::English, "");
    //  "Heatran is already selected." is about the menu. Nothing happened in the battle.
    add("Battle/OptionalSwitch_4.png", Language::English, "");
}


}
}
}
