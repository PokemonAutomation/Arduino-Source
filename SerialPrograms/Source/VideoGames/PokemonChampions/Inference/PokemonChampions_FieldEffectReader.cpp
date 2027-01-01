/*  Field Effect Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonChampions_FieldEffectReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

//  The lamps of the stadium can be right behind the text. They are around 200, and the letters 245.
constexpr int MIN_TEXT_LEVEL = 165;
constexpr int MAX_TEXT_LEVEL = 235;

//  The name starts at the left edge of its part. The number of turns is always at the same place.
//  These are relative to the width of the box.
constexpr double NAME_WIDTH = 0.8669;
constexpr double MAX_NAME_START = 0.0292;
constexpr double TURNS_LEFT = 0.8911;

//  There can be bright things behind the text, like snowflakes. They are not a part of the name if they
//  are this far from it. The widest space is the Japanese one, which is as wide as a letter.
constexpr double MAX_GAP = 0.0615;

//  How much of the box is white because of a text, at least.
constexpr double MIN_TEXT_WHITE = 0.00333;
//  How much of a text is white, at most.
constexpr double MAX_TEXT_DENSITY = 0.35;

//  If a text can't be read, try again after this. Something may have been behind it.
constexpr std::chrono::milliseconds RETRY_DELAY(300);


struct EffectText{
    ImageRGB32 image;                   //  The box.
    PackedBinaryMatrix matrix;          //  The white pixels of it.
    //  The name, and then the number of turns if there is one. Empty if there is no text.
    std::vector<ImagePixelBox> parts;
};

size_t count_pixels(const PackedBinaryMatrix& matrix, size_t min_x, size_t max_x){
    size_t pixels = 0;
    for (size_t y = 0; y < matrix.height(); y++){
        for (size_t x = min_x; x < max_x; x++){
            pixels += matrix.get(x, y);
        }
    }
    return pixels;
}
//  Is there a text between these columns?
bool is_text(const PackedBinaryMatrix& matrix, size_t min_x, size_t max_x){
    const size_t pixels = count_pixels(matrix, min_x, max_x);
    return pixels >= MIN_TEXT_WHITE * matrix.width() * matrix.height() &&
        pixels <= MAX_TEXT_DENSITY * (max_x - min_x) * matrix.height();
}

EffectText find_effect_text(const ImageViewRGB32& screen){
    EffectText text;
    text.image = extract_box_reference(screen, field_effect_box()).copy();
    text.matrix = compress_rgb32_to_binary_range(text.image, 0xffc0c0c0, 0xffffffff);

    const size_t width = text.matrix.width();
    const size_t height = text.matrix.height();
    const size_t name_width = (size_t)std::lround(NAME_WIDTH * width);
    const size_t turns_left = (size_t)std::lround(TURNS_LEFT * width);

    size_t name_end = 0;
    for (size_t x = 0; x < name_width; x++){
        if (x > (name_end == 0 ? MAX_NAME_START * width : name_end + MAX_GAP * width)){
            break;
        }
        if (count_pixels(text.matrix, x, x + 1) > 0){
            name_end = x + 1;
        }
    }
    if (!is_text(text.matrix, 0, name_end)){
        return text;
    }
    text.parts.emplace_back(0, 0, name_end, height);

    if (is_text(text.matrix, turns_left, width)){
        text.parts.emplace_back(turns_left, 0, width, height);
    }
    return text;
}

//  Read e.g. "4/5". There is always one digit on each side of the slash.
bool read_turns(const std::string& text, FieldEffectTurns& effect){
    std::vector<int> digits;
    std::string characters;
    for (char ch : text){
        if (ch >= '0' && ch <= '9'){
            digits.emplace_back(ch - '0');
        }
        if (ch > ' '){
            characters += ch;
        }
    }
    //  With something bright behind it, the OCR can read the slash as a digit, or a 1 as a letter.
    if (digits.size() != 2 && characters.size() == 3){
        digits.clear();
        for (char ch : {characters[0], characters[2]}){
            if (ch >= '0' && ch <= '9'){
                digits.emplace_back(ch - '0');
            }else if (std::string_view("iIl|").contains(ch)){
                digits.emplace_back(1);
            }
        }
    }
    if (digits.size() != 2 || digits[0] == 0 || digits[0] > digits[1]){
        return false;
    }
    effect.turns = digits[0];
    effect.total_turns = digits[1];
    return true;
}

//  `all_read` is false if there is a number of turns, but it can't be read.
std::optional<FieldEffectTurns> read_effect_text(
    Logger& logger, Language language, const EffectText& text, bool& all_read
){
    all_read = false;
    if (text.parts.empty()){
        return std::nullopt;
    }

    auto read = [&](Language part_language, const ImagePixelBox& part){
        const size_t padding = (size_t)std::lround(0.222 * part.height());
        ImagePixelBox box(part.min_x, part.min_y, part.max_x + padding, part.max_y);
        box.clip(text.image.width(), text.image.height());
        return OCR::ocr_read(part_language, white_text_to_black(
            extract_box_reference(text.image, box), false, MIN_TEXT_LEVEL, MAX_TEXT_LEVEL
        ));
    };

    std::string str = read(language, text.parts[0]);
    const std::optional<FieldEffect> effect = BattleTextParser::instance().parse_field_effect(language, str);
    if (!effect){
        logger.log("Field effect: \"" + str + "\" -> Not an effect.", LogLevel::Warning);
        return std::nullopt;
    }

    FieldEffectTurns ret{*effect};
    all_read = true;
    if (text.parts.size() > 1){
        const std::string turns = read(Language::English, text.parts[1]);
        all_read = read_turns(turns, ret);
        str += " " + turns;
    }
    logger.log("Field effect: \"" + str + "\" -> " + ret.to_str(), all_read ? LogLevel::Info : LogLevel::Warning);
    return ret;
}

}



std::string FieldEffectTurns::to_str() const{
    std::string ret = FIELD_EFFECT_TYPE_SLUGS().get_string(effect.type) + " " + effect.value;
    if (turns > 0){
        ret += ": " + std::to_string(turns) + "/" + std::to_string(total_turns);
    }
    return ret;
}

ImageFloatBox field_effect_box(){
    return ImageFloatBox(0.1719, 0.0426, 0.2583, 0.0333);
}

std::optional<FieldEffectTurns> read_field_effect(
    Logger& logger, Language language, const ImageViewRGB32& screen
){
    if (!screen){
        return std::nullopt;
    }
    bool all_read;
    return read_effect_text(logger, language, find_effect_text(screen), all_read);
}



FieldEffectWatcher::FieldEffectWatcher(Logger& logger, Language language, EffectCallback on_effect)
    : VisualInferenceCallback("FieldEffectWatcher")
    , m_logger(logger)
    , m_language(language)
    , m_on_effect(std::move(on_effect))
{}

void FieldEffectWatcher::make_overlays(VideoOverlaySet& items) const{
    items.add(COLOR_GREEN, field_effect_box());
}

bool FieldEffectWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    if (!frame){
        return false;
    }

    const EffectText text = find_effect_text(frame);
    if (!m_stabilizer.process_text(text.matrix, text.parts, timestamp, RETRY_DELAY)){
        return false;
    }
    bool all_read;
    const std::optional<FieldEffectTurns> effect = read_effect_text(m_logger, m_language, text, all_read);
    if (effect && (all_read || m_stabilizer.is_last_attempt())){
        m_stabilizer.set_read();
        m_on_effect(*effect, timestamp);
    }
    return false;
}



class Test_FieldEffectReader : public ImageUnitTest{
public:
    //  `expected`: `FieldEffectTurns::to_str()`. Empty if there is no effect.
    Test_FieldEffectReader(const std::string& image, Language language, std::string expected)
        : ImageUnitTest("PokemonChampions::FieldEffectReader - " + image, {image})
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
        const std::optional<FieldEffectTurns> effect = read_field_effect(logger, m_language, images[0]);
        const std::string received = effect ? effect->to_str() : "";
        if (received != m_expected){
            return "Expected \"" + m_expected + "\", received \"" + received + "\"";
        }
        return true;
    }

    const Language m_language;
    const std::string m_expected;
};

void add_tests_FieldEffectReader(UnitTestDatabase& database){
    auto add = [&](const std::string& image, std::string expected){
        database.add<Test_FieldEffectReader>(
            "PokemonChampions/Battle/" + image, Language::English, std::move(expected)
        );
    };
    add("Doubles_1.png", "weather snow: 4/5");
    add("Doubles_4.png", "weather snow: 5/5");
    add("Doubles_7.png", "field trick-room: 4/5");
    add("Doubles_8.png", "terrain psychic: 4/5");
    add("Singles_6.png", "terrain psychic: 1/5");
    //  The menu to choose a target.
    add("Doubles_9.png", "side aurora-veil: 7/8");
    add("Doubles_10.png", "field trick-room: 2/5");
    add("Doubles_12.png", "weather sandstorm: 3/5");
    add("Doubles_13.png", "weather rain: 3/5");
    //  There is a Pokemon, or a bright background, behind the number of turns.
    add("Doubles_14.png", "terrain grassy: 2/5");
    add("Doubles_15.png", "weather snow: 1/5");
    add("Doubles_16.png", "side tailwind: 2/4");
    add("Doubles_17.png", "field trick-room: 4/5");
    add("Singles_12.png", "weather sandstorm: 3/5");
    //  These have no number of turns. Toxic Spikes has its number of layers there.
    add("Singles_13.png", "side toxic-spikes");
    add("Singles_16.png", "side stealth-rock");
    //  The lists of the Pokemon.
    add("OptionalSwitch_3.png", "weather sun: 5/5");
    add("RequiredSwitch_6.png", "weather sandstorm: 2/5");
    //  It is fading out.
    add("Doubles_2.png", "");
    add("Doubles_3.png", "");
    add("Doubles_6.png", "");
    add("Singles_1.png", "");
    add("Text_English_1.png", "");
}


}
}
}
