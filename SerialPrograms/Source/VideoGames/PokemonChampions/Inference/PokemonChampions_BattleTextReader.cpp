/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <cstdlib>
#include <vector>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_BattleTextReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  Everything below is in pixels from the top left of the text box, on a 1920x1080 screen.
constexpr size_t TEXT_WIDTH = 1308;
constexpr size_t TEXT_HEIGHT = 130;
constexpr size_t LINE_HEIGHT = TEXT_HEIGHT / 2;

//  The text starts at the left edge of the box.
constexpr size_t MAX_TEXT_START = 45;

//  There can be bright things behind the text. They are not a part of it if they are this far from
//  the last letter. The widest space is the Japanese one, which is as wide as a letter.
constexpr size_t MAX_GAP = 70;

//  Each column of a line has a few pixels of text at most. A bright background has more.
constexpr size_t MIN_TEXT_PIXELS = 60;
constexpr double MAX_TEXT_DENSITY = 0.45;

//  Anything this far from the white pixels of the letters isn't a part of them. This has to keep the
//  smooth edges of the letters, and the thin strokes of the Chinese ones.
constexpr size_t LETTER_MARGIN = 6;

//  The letters start around 15 pixels below the top of a line. This leaves enough space for the accents
//  of the capital letters. Anything above this isn't a part of the text.
constexpr size_t MIN_LETTER_TOP = 6;

//  How many of the text pixels can change between two frames with the same text.
constexpr double MAX_TEXT_CHANGE = 0.15;

//  If the same message is back after less than this, it is because it wasn't detected for a moment.
constexpr std::chrono::milliseconds SAME_MESSAGE_WINDOW(500);

//  If a text can't be read, try again after this. Something may have been in front of it.
constexpr std::chrono::milliseconds RETRY_DELAY(300);
constexpr size_t MAX_ATTEMPTS = 3;

//  If only the first line looks like a message, it has to be a whole one: the first half of a message
//  can be close to another message.
constexpr double MAX_FIRST_LINE_ERROR = 0.10;


//  Where the text is on a line. The width is 0 if there is none.
ImagePixelBox find_line(const PackedBinaryMatrix& matrix, size_t line){
    const size_t top = line * LINE_HEIGHT;
    const size_t bottom = top + LINE_HEIGHT;

    size_t min_x = 0;
    size_t max_x = 0;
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
            if (x > MAX_TEXT_START){
                break;
            }
            min_x = x;
        }else if (x - max_x > MAX_GAP){
            break;
        }
        max_x = x + 1;
        pixels += column;
    }

    const ImagePixelBox NONE(0, top, 0, bottom);
    if (pixels < MIN_TEXT_PIXELS || pixels > MAX_TEXT_DENSITY * (max_x - min_x) * LINE_HEIGHT){
        return NONE;
    }
    return ImagePixelBox(min_x, top, max_x, bottom);
}


struct BattleText{
    ImageRGB32 image;                   //  The text box.
    PackedBinaryMatrix matrix;          //  The white pixels of it.
    std::vector<ImagePixelBox> lines;   //  Empty if there is no text.
};

BattleText find_battle_text(const ImageViewRGB32& screen){
    BattleText text;
    text.image = extract_box_reference(screen, battle_text_box()).scale_to(TEXT_WIDTH, TEXT_HEIGHT);
    //  The text is white, except for "critical hit", which is yellow.
    text.matrix = compress_rgb32_to_binary_range(text.image, 0xffc0c0c0, 0xffffffff);
    text.matrix |= compress_rgb32_to_binary_range(text.image, 0xffd0d000, 0xffffff90);
    for (size_t line = 0; line < 2; line++){
        const ImagePixelBox box = find_line(text.matrix, line);
        if (box.width() == 0){
            break;
        }
        text.lines.emplace_back(box);
    }
    return text;
}

//  Copy a line of text, with black instead of what isn't close to a letter.
//  A Pokemon behind the text can be bright enough to look like a part of it. Then the OCR thinks that
//  the line is taller than it is, and shrinks the letters until it misses some.
ImageRGB32 extract_letters(const BattleText& text, const ImagePixelBox& line){
    ImageRGB32 ret(line.width(), line.height());
    ret.fill(0xff000000);
    for (size_t y = line.min_y + MIN_LETTER_TOP; y < line.max_y; y++){
        for (size_t x = line.min_x; x < line.max_x; x++){
            if (!text.matrix.get(x, y)){
                continue;
            }
            const size_t min_x = std::max(x, line.min_x + LETTER_MARGIN) - LETTER_MARGIN;
            const size_t min_y = std::max(y, line.min_y + LETTER_MARGIN) - LETTER_MARGIN;
            const size_t max_x = std::min(x + LETTER_MARGIN + 1, (size_t)line.max_x);
            const size_t max_y = std::min(y + LETTER_MARGIN + 1, (size_t)line.max_y);
            for (size_t r = min_y; r < max_y; r++){
                for (size_t c = min_x; c < max_x; c++){
                    ret.pixel(c - line.min_x, r - line.min_y) = text.image.pixel(c, r);
                }
            }
        }
    }
    return ret;
}

std::optional<BattleEvent> read_battle_text(
    Logger& logger, Language language, const BattleText& text, BattleFormat format
){
    if (text.lines.empty()){
        return std::nullopt;
    }

    std::vector<std::string> lines;
    for (const ImagePixelBox& line : text.lines){
        const size_t PADDING = 8;
        ImagePixelBox box(
            line.min_x - std::min(line.min_x, PADDING), line.min_y,
            line.max_x + PADDING, line.max_y
        );
        box.clip(TEXT_WIDTH, TEXT_HEIGHT);
        lines.emplace_back(OCR::ocr_read(language, white_text_to_black(extract_letters(text, box), true)));
    }

    std::string str = lines[0];
    std::optional<BattleEvent> event;
    if (lines.size() > 1){
        str += " " + lines[1];
        event = BattleTextParser::instance().parse(language, lines[0] + "\n" + lines[1], format);
    }
    if (!event){
        //  The second line can also be something bright below a message with a single line.
        event = BattleTextParser::instance().parse(language, lines[0], format);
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



ImageRGB32 white_text_to_black(const ImageViewRGB32& image, bool allow_yellow){
    const int MIN_LEVEL = 110;      //  This and below is the background.
    const int MAX_LEVEL = 210;      //  This and above is the inside of a letter.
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
            const int text = std::clamp((level - MIN_LEVEL) * 255 / (MAX_LEVEL - MIN_LEVEL), 0, 255);
            const uint32_t value = 255 - text;
            ret.pixel(x, y) = 0xff000000 | value << 16 | value << 8 | value;
        }
    }
    return ret;
}

bool is_same_battle_text(
    const PackedBinaryMatrix& matrix, const std::vector<ImagePixelBox>& lines,
    const PackedBinaryMatrix& last_matrix, const std::vector<ImagePixelBox>& last_lines
){
    if (lines.size() != last_lines.size()){
        return false;
    }

    size_t pixels = 0;
    size_t changed = 0;
    for (size_t c = 0; c < lines.size(); c++){
        const size_t min_x = std::min(lines[c].min_x, last_lines[c].min_x);
        const size_t max_x = std::max(lines[c].max_x, last_lines[c].max_x);
        for (size_t y = lines[c].min_y; y < lines[c].max_y; y++){
            for (size_t x = min_x; x < max_x; x++){
                const bool current = matrix.get(x, y);
                pixels += current;
                changed += current != last_matrix.get(x, y);
            }
        }
    }
    return changed <= pixels * MAX_TEXT_CHANGE;
}

ImageFloatBox battle_text_box(){
    return ImageFloatBox(306. / 1920, 786. / 1080, TEXT_WIDTH / 1920., TEXT_HEIGHT / 1080.);
}

std::optional<BattleEvent> read_battle_text(
    Logger& logger, Language language,
    const ImageViewRGB32& screen,
    BattleFormat format
){
    if (!screen){
        return std::nullopt;
    }
    return read_battle_text(logger, language, find_battle_text(screen), format);
}



BattleTextWatcher::BattleTextWatcher(
    Logger& logger, Language language, BattleFormat format, EventCallback on_event
)
    : VisualInferenceCallback("BattleTextWatcher")
    , m_logger(logger)
    , m_language(language)
    , m_format(format)
    , m_on_event(std::move(on_event))
{}

void BattleTextWatcher::make_overlays(VideoOverlaySet& items) const{
    items.add(COLOR_GREEN, battle_text_box());
}

bool BattleTextWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    if (!frame){
        return false;
    }

    BattleText text = find_battle_text(frame);
    if (text.lines.empty()){
        m_last_lines.clear();
        m_attempts = 0;
        return false;
    }

    //  The last message can come back if something hid it for a moment, or if it changed enough to
    //  look like another text. If the text never went away for long, it is still the same message.
    if (timestamp - m_last_seen >= SAME_MESSAGE_WINDOW){
        m_last_event.clear();
    }
    m_last_seen = timestamp;

    //  The text fades in. So wait until it stops changing before reading it.
    const bool same = is_same_battle_text(text.matrix, text.lines, m_last_matrix, m_last_lines);
    m_last_matrix = text.matrix.copy();
    m_last_lines = text.lines;
    if (!same){
        m_attempts = 0;
        return false;
    }
    if (m_attempts >= MAX_ATTEMPTS || (m_attempts > 0 && timestamp - m_last_attempt < RETRY_DELAY)){
        return false;
    }
    m_attempts++;
    m_last_attempt = timestamp;

    const std::optional<BattleEvent> event = read_battle_text(m_logger, m_language, text, m_format);
    if (!event){
        return false;
    }
    m_attempts = MAX_ATTEMPTS;

    std::string str = event->label + " " + event->to_str();
    if (str != m_last_event){
        m_last_event = std::move(str);
        m_on_event(*event, timestamp);
    }
    return false;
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

//  A message is on the screen for many frames. The watcher has to report it once each time.
class Test_BattleTextWatcher : public ImageUnitTest{
public:
    Test_BattleTextWatcher(
        const std::string& first, const std::string& second, Language language,
        std::vector<std::string> expected
    )
        : ImageUnitTest("PokemonChampions::BattleTextWatcher - " + first, {first, second})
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
        ImageRGB32 blank(images[0].width(), images[0].height());
        blank.fill(0xff000000);

        std::vector<std::string> received;
        BattleTextWatcher watcher(logger, m_language, BattleFormat::UNKNOWN, [&](const BattleEvent& event, WallClock){
            received.emplace_back(event.to_str());
        });

        WallClock time = current_time();
        auto show = [&](const ImageRGB32& image, size_t frames){
            for (size_t c = 0; c < frames; c++){
                watcher.process_frame(image, time);
                time += std::chrono::milliseconds(100);
            }
        };
        show(blank, 2);
        show(images[0], 10);
        show(blank, 1);         //  Not detected for a moment
        show(images[0], 5);
        show(images[1], 10);
        show(blank, 10);
        show(images[1], 1);     //  Too short to be a message
        show(blank, 10);
        show(images[1], 10);

        if (received != m_expected){
            std::string str;
            for (const std::string& event : received){
                str += "\"" + event + "\" ";
            }
            return "Received " + str;
        }
        return true;
    }

    const Language m_language;
    const std::vector<std::string> m_expected;
};

void add_tests_BattleTextReader(UnitTestDatabase& database){
    auto add = [&](const std::string& image, Language language, std::string expected){
        database.add<Test_BattleTextReader>("PokemonChampions/" + image, language, std::move(expected));
    };
    add("Battle/Doubles_4.png", Language::English, "fainted: own metagross");
    add("Battle/Text_English_1.png", Language::English, "other (BTL_STRID_SET_Juuden_E): opponent ampharos");
    add("Battle/Text_English_2.png", Language::English, "move-used: own heatran, flash-cannon");
    add("Battle/Text_English_3.png", Language::English, "critical-hit");
    add("Battle/Text_English_4.png", Language::English, "mega-evolved: opponent ampharos, ampharos");
    add("Battle/Text_English_5.png", Language::English, "battle-ended forfeit");
    //  There is a bright Pokemon behind a long line.
    add("Battle/Text_English_6.png", Language::English, "stat-changed +2: opponent polteageist, attack, sp-atk, speed");
    add("Battle/Text_English_7.png", Language::English, "stats-reset lowered: opponent polteageist, white-herb");
    add("Battle/Popup_English_1.png", Language::English, "item-revealed air-balloon: own heatran");
    add("Battle/Popup_English_2.png", Language::English, "stat-changed -1: opponent ceruledge, defense");
    add("Battle/Text_German_1.png", Language::German, "sent-out: own dragonite");
    add("Battle/Text_Korean_1.png", Language::Korean, "fainted: opponent glimmora");
    add("Battle/Text_Korean_2.png", Language::Korean, "weather-started sun");
    add("Battle/Text_ChineseTraditional_1.png", Language::ChineseTraditional, "move-used: opponent lopunny, fake-out");
    add("Battle/Doubles_1.png", Language::English, "");
    add("Battle/Singles_5.png", Language::English, "");
    //  The clock is in the text box, next to a bright Pokemon.
    add("Battle/Singles_8.png", Language::English, "");
    add("TeamPreviewReader/RankedSingles_1.png", Language::English, "");

    database.add<Test_BattleTextWatcher>(
        "PokemonChampions/Battle/Text_English_1.png",
        "PokemonChampions/Battle/Text_English_2.png",
        Language::English,
        std::vector<std::string>{
            "other (BTL_STRID_SET_Juuden_E): opponent ampharos",
            "move-used: own heatran, flash-cannon",
            "move-used: own heatran, flash-cannon",
        }
    );
}


}
}
}
