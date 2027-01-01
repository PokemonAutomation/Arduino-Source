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
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/Images/ImageFilter.h"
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
    //  The text starts at most this far from the edge that it is aligned to. Relative to the width of the box.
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
constexpr TextLayout POPUP_LAYOUT{
    .max_margin = 0.0462,
    .max_gap = 0.1025,
    .min_white = 0.00148,
};

//  The text is between these, even with accents. The edges of the plate are more transparent.
//  Relative to the height of the box.
constexpr double POPUP_TEXT_TOP = 0.1167;
constexpr double POPUP_TEXT_BOTTOM = 0.9167;

//  The text of a popup is on a dark blue plate that lets a bit of the background through. This is the part
//  of it that isn't too transparent. Relative to the box of the popup.
const ImageFloatBox OWN_PLATE_BOX(0, POPUP_TEXT_TOP, 0.635, POPUP_TEXT_BOTTOM - POPUP_TEXT_TOP);
const ImageFloatBox OPPONENT_PLATE_BOX(0.365, POPUP_TEXT_TOP, 0.635, POPUP_TEXT_BOTTOM - POPUP_TEXT_TOP);
//  Pixels with at least this much red, green and blue are letters, or their smooth edges. They don't count
//  for the color of the plate, which is about 112 on a white background.
constexpr uint32_t MIN_PLATE_LETTER_COLOR = 0xff828282;
//  How much of the plate can be letters. It is up to 0.12 in English.
constexpr double MAX_PLATE_LETTERS = 0.25;
constexpr double MAX_PLATE_BRIGHTNESS = 120;
//  Your team on the team preview screen is 215.
constexpr double MAX_PLATE_BLUE = 150;
//  Up to 72 if something bright is behind the plate.
constexpr double MAX_PLATE_STDDEV = 90;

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

//  How many of the text pixels can change between two frames with the same text.
constexpr double MAX_TEXT_CHANGE = 0.15;

//  If the same message is back after less than this, it is because it wasn't detected for a moment.
constexpr std::chrono::milliseconds SAME_MESSAGE_WINDOW(500);

//  If a text can't be read, try again after this.
constexpr std::chrono::milliseconds MESSAGE_RETRY_DELAY(300);
constexpr std::chrono::milliseconds POPUP_RETRY_DELAY(200);
constexpr size_t MAX_ATTEMPTS = 3;

//  If only the first line looks like a message, it has to be a whole one: the first half of a message
//  can be close to another message.
constexpr double MAX_FIRST_LINE_ERROR = 0.10;


BattleSide popup_side(BattlePopupSlot slot){
    return slot == BattlePopupSlot::OWN_TOP || slot == BattlePopupSlot::OWN_BOTTOM
        ? BattleSide::OWN
        : BattleSide::OPPONENT;
}


//  Is it the same text on two frames? `lines` is where the text is on each one.
bool is_same_text(
    const PackedBinaryMatrix& matrix, const std::vector<ImagePixelBox>& lines,
    const PackedBinaryMatrix& last_matrix, const std::vector<ImagePixelBox>& last_lines
){
    if (lines.size() != last_lines.size()){
        return false;
    }
    //  The resolution of the video changed.
    if (matrix.width() != last_matrix.width() || matrix.height() != last_matrix.height()){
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

//  Find where the text is on a line of `matrix`, the white pixels of a text box. The width is 0 if there
//  is none. `from_right`: the text is aligned to the right edge.
ImagePixelBox find_text_line(
    const PackedBinaryMatrix& matrix, size_t line,
    const TextLayout& layout, bool from_right = false
){
    const size_t line_height = matrix.height() / 2;
    const size_t top = line * line_height;
    const size_t bottom = top + line_height;
    const double max_margin = layout.max_margin * matrix.width();
    const double max_gap = layout.max_gap * matrix.width();
    const double min_pixels = layout.min_white * matrix.width() * line_height;

    //  Distances from the edge that the text is aligned to.
    size_t start = 0;
    size_t end = 0;
    size_t pixels = 0;
    for (size_t c = 0; c < matrix.width(); c++){
        const size_t x = from_right ? matrix.width() - 1 - c : c;
        size_t column = 0;
        for (size_t y = top; y < bottom; y++){
            column += matrix.get(x, y);
        }
        if (column == 0){
            continue;
        }
        if (pixels == 0){
            if (c > max_margin){
                break;
            }
            start = c;
        }else if (c - end > max_gap){
            break;
        }
        end = c + 1;
        pixels += column;
    }

    if (pixels < min_pixels || pixels > MAX_TEXT_DENSITY * (end - start) * line_height){
        return ImagePixelBox(0, top, 0, bottom);
    }
    return from_right
        ? ImagePixelBox(matrix.width() - end, top, matrix.width() - start, bottom)
        : ImagePixelBox(start, top, end, bottom);
}

struct BattleText{
    ImageRGB32 image;                   //  The text box.
    PackedBinaryMatrix matrix;          //  The white pixels of it.
    std::vector<ImagePixelBox> lines;   //  Empty if there is no text.
};

ImageFloatBox message_box(){
    return ImageFloatBox(0.1594, 0.7278, 0.68125, 0.1204);
}
//  The text of the popup, without the icon next to it.
ImageFloatBox popup_box(BattlePopupSlot slot){
    const bool own = popup_side(slot) == BattleSide::OWN;
    const bool top = slot == BattlePopupSlot::OWN_TOP || slot == BattlePopupSlot::OPPONENT_TOP;
    return ImageFloatBox(own ? 0.08125 : 0.6875, top ? 0.35 : 0.4833, 0.23125, 0.1111);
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

//  There are always two lines, or none if there is no popup.
BattleText find_popup(const ImageViewRGB32& screen, BattlePopupSlot slot){
    const bool own = popup_side(slot) == BattleSide::OWN;
    BattleText text;
    text.image = extract_box_reference(screen, popup_box(slot)).copy();

    const ImageViewRGB32 plate_image = extract_box_reference(
        text.image, own ? OWN_PLATE_BOX : OPPONENT_PLATE_BOX
    );
    //  image_stats() ignores transparent pixels.
    const ImageStats plate = image_stats(filter_rgb32_range(
        plate_image, MIN_PLATE_LETTER_COLOR, 0xffffffff, Color(0), true
    ));
    const double pixels = (double)(plate_image.width() * plate_image.height());
    if (plate.count < (1 - MAX_PLATE_LETTERS) * pixels ||
        plate.average.r > MAX_PLATE_BRIGHTNESS ||
        plate.average.g > MAX_PLATE_BRIGHTNESS ||
        plate.average.b > MAX_PLATE_BLUE ||
        plate.stddev.sum() > MAX_PLATE_STDDEV
    ){
        return text;
    }

    text.matrix = compress_rgb32_to_binary_range(text.image, 0xffc0c0c0, 0xffffffff);
    const size_t text_top = (size_t)std::lround(POPUP_TEXT_TOP * text.matrix.height());
    const size_t text_bottom = (size_t)std::lround(POPUP_TEXT_BOTTOM * text.matrix.height());
    for (size_t y = 0; y < text.matrix.height(); y++){
        if (y >= text_top && y < text_bottom){
            continue;
        }
        for (size_t x = 0; x < text.matrix.width(); x++){
            text.matrix.set(x, y, false);
        }
    }
    for (size_t line = 0; line < 2; line++){
        //  Your text starts at the left edge of the box. The opponent's ends at the right edge.
        const ImagePixelBox box = find_text_line(text.matrix, line, POPUP_LAYOUT, !own);
        if (box.width() == 0){
            text.lines.clear();
            break;
        }
        text.lines.emplace_back(box);
    }
    return text;
}

//  The image to give to the OCR for this line: a bit wider than the text, with black instead of what isn't
//  close to a letter.
//  What is behind the text, or next to the plate of a popup, can be bright enough to look like a part of
//  it. Then the OCR thinks that the line is taller than it is, and shrinks the letters until it misses some.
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

std::optional<BattleEvent> read_popup(
    Logger& logger, Language language,
    const BattleText& text, BattlePopupSlot slot
){
    if (text.lines.empty()){
        return std::nullopt;
    }

    std::array<std::string, 2> lines;
    for (size_t c = 0; c < lines.size(); c++){
        lines[c] = OCR::ocr_read(language, white_text_to_black(extract_letters(text, text.lines[c])));
    }

    const std::optional<BattleEvent> event = BattleTextParser::instance().parse_popup(
        language, lines[0], lines[1], popup_side(slot)
    );
    const std::string str = "Battle popup: \"" + lines[0] + " " + lines[1] + "\" -> ";
    if (event){
        logger.log(str + event->to_str());
    }else{
        logger.log(str + "Not an Ability or an item.", LogLevel::Warning);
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


bool BattleTextStabilizer::process_text(
    const PackedBinaryMatrix& matrix, const std::vector<ImagePixelBox>& lines,
    WallClock timestamp, std::chrono::milliseconds retry_delay
){
    if (lines.empty()){
        m_last_lines.clear();
        m_attempts = 0;
        return false;
    }

    if (timestamp - m_last_seen >= SAME_MESSAGE_WINDOW){
        m_last_message.clear();
    }
    m_last_seen = timestamp;

    const bool same = is_same_text(matrix, lines, m_last_matrix, m_last_lines);
    m_last_matrix = matrix.copy();
    m_last_lines = lines;
    if (!same){
        m_attempts = 0;
        return false;
    }
    if (m_attempts >= MAX_ATTEMPTS || (m_attempts > 0 && timestamp - m_last_attempt < retry_delay)){
        return false;
    }
    m_attempts++;
    m_last_attempt = timestamp;
    return true;
}
bool BattleTextStabilizer::is_last_attempt() const{
    return m_attempts >= MAX_ATTEMPTS;
}
void BattleTextStabilizer::set_read(){
    m_attempts = MAX_ATTEMPTS;
}
bool BattleTextStabilizer::is_new_message(std::string message){
    if (message == m_last_message){
        return false;
    }
    m_last_message = std::move(message);
    return true;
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
std::optional<BattleEvent> read_battle_popup(
    Logger& logger, Language language,
    const ImageViewRGB32& screen, BattlePopupSlot slot
){
    if (!screen){
        return std::nullopt;
    }
    return read_popup(logger, language, find_popup(screen, slot), slot);
}



BattleTextWatcher::BattleTextWatcher(Logger& logger, Language language, EventCallback on_event)
    : VisualInferenceCallback("BattleTextWatcher")
    , m_logger(logger)
    , m_language(language)
    , m_on_event(std::move(on_event))
{}

void BattleTextWatcher::make_overlays(VideoOverlaySet& items) const{
    items.add(COLOR_GREEN, message_box());
    for (BattlePopupSlot slot : ALL_BATTLE_POPUP_SLOTS){
        items.add(COLOR_GREEN, popup_box(slot));
    }
}

bool BattleTextWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    if (!frame){
        return false;
    }

    auto report = [&](BattleTextStabilizer& stabilizer, const std::optional<BattleEvent>& event){
        if (!event){
            return;
        }
        stabilizer.set_read();
        if (stabilizer.is_new_message(event->label + " " + event->to_str())){
            m_on_event(*event, timestamp);
        }
    };

    const BattleText message = find_message(frame);
    if (m_message_stabilizer.process_text(message.matrix, message.lines, timestamp, MESSAGE_RETRY_DELAY)){
        report(m_message_stabilizer, read_message(m_logger, m_language, message));
    }
    for (BattlePopupSlot slot : ALL_BATTLE_POPUP_SLOTS){
        BattleTextStabilizer& stabilizer = m_popup_stabilizers[(size_t)slot];
        const BattleText popup = find_popup(frame, slot);
        if (stabilizer.process_text(popup.matrix, popup.lines, timestamp, POPUP_RETRY_DELAY)){
            report(stabilizer, read_popup(m_logger, m_language, popup, slot));
        }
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

class Test_BattlePopupReader : public ImageUnitTest{
public:
    //  `expected`: `BattleEvent::to_str()` of each popup on the screen.
    Test_BattlePopupReader(const std::string& image, Language language, std::vector<std::string> expected)
        : ImageUnitTest("PokemonChampions::BattlePopupReader - " + image, {image})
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
        std::vector<std::string> received;
        for (BattlePopupSlot slot : ALL_BATTLE_POPUP_SLOTS){
            if (const std::optional<BattleEvent> event = read_battle_popup(logger, m_language, images[0], slot)){
                received.emplace_back(event->to_str());
            }
        }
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
        BattleTextWatcher watcher(logger, m_language, [&](const BattleEvent& event, WallClock){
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

    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Popup_English_1.png", Language::English,
        std::vector<std::string>{"item-used: own heatran, air-balloon"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Popup_English_2.png", Language::English,
        std::vector<std::string>{"ability-revealed: opponent ceruledge, weak-armor"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Popup_English_3.png", Language::English,
        std::vector<std::string>{"ability-revealed: own ninetales, snow-warning"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Popup_English_4.png", Language::English,
        std::vector<std::string>{
            "ability-revealed: own heatran, synchronize",
            "ability-revealed: opponent umbreon, flash-fire",
        }
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Doubles_5.png", Language::English,
        std::vector<std::string>{"item-used: opponent indeedee, rocky-helmet"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Text_English_12.png", Language::English,
        std::vector<std::string>{"ability-revealed: opponent greninja, battle-bond"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Text_English_15.png", Language::English,
        std::vector<std::string>{"ability-revealed: opponent heatran, water-compaction"}
    );
    //  Something bright is behind the plate.
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Text_English_21.png", Language::English,
        std::vector<std::string>{"item-used: own farigiraf, sitrus-berry"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Text_English_22.png", Language::English,
        std::vector<std::string>{"item-used: own basculegion, focus-sash"}
    );
    database.add<Test_BattlePopupReader>(
        "PokemonChampions/Battle/Text_English_23.png", Language::English,
        std::vector<std::string>{"item-used: opponent regidrago, life-orb"}
    );

    //  There is no popup on these.
    for (const char* image : {
        "Battle/Doubles_1.png",
        "Battle/Doubles_7.png",
        "Battle/Doubles_9.png",
        "Battle/Singles_1.png",
        "Battle/Singles_2.png",
        "Battle/Singles_3.png",
        "Battle/Text_English_2.png",
        "Battle/Text_English_3.png",
        "TeamPreviewReader/RankedDoubles_1.png",
        "TeamPreviewReader/RankedSingles_1.png",
    }){
        database.add<Test_BattlePopupReader>(
            std::string("PokemonChampions/") + image, Language::English, std::vector<std::string>{}
        );
    }
}


}
}
}
