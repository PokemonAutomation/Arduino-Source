/*  BDSP Summary Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <sstream>
#include <string>
#include <vector>
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/OCR/OCR_NumberReader.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Pokemon/Inference/Pokemon_NatureReader.h"
#include "PokemonBDSP/Inference/BoxSystem/PokemonBDSP_BoxNatureDetector.h"
#include "Tests/ImageUnitTest.h"
#include "Tests/TestUtils.h"
#include "PokemonBDSP_SummaryReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


static const std::vector<OCR::TextColorRange>& MEMO_TEXT_FILTERS(){
    //  Only the nature word is red. The rest of the line is black, so we leave
    //  black out. In each range the lowest red value is above the highest green
    //  and blue values, so gray pixels never pass.
    static std::vector<OCR::TextColorRange> filters{
        {0xffa00000, 0xffff8080},
        {0xff800000, 0xffff6060},
    };
    return filters;
}


const LanguageSet& summary_nature_languages(){
    return NATURE_READER().languages();
}


SummaryReader::SummaryReader(Color color)
    : m_color(color)
    , m_box_nature (0.055, 0.190, 0.410, 0.062)
    , m_box_gender (0.790, 0.094, 0.024, 0.040)
    , m_box_hp     (0.228, 0.168, 0.080, 0.054)
    , m_box_attack (0.376, 0.288, 0.048, 0.052)
    , m_box_defense(0.376, 0.436, 0.048, 0.052)
    , m_box_spatk  (0.112, 0.288, 0.048, 0.052)
    , m_box_spdef  (0.112, 0.436, 0.048, 0.052)
    , m_box_speed  (0.242, 0.543, 0.048, 0.052)
    , m_box_shiny  (0.0990, 0.6157, 0.0521, 0.0528)
{}

void SummaryReader::make_memo_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_box_nature, "nature");
    items.add(m_color, m_box_gender, "gender");
}

void SummaryReader::make_skills_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_box_gender, "gender");
    items.add(m_color, m_box_hp, "hp");
    items.add(m_color, m_box_attack, "atk");
    items.add(m_color, m_box_defense, "def");
    items.add(m_color, m_box_spatk, "spatk");
    items.add(m_color, m_box_spdef, "spdef");
    items.add(m_color, m_box_speed, "spe");
}


NatureCheckerValue SummaryReader::read_nature(
    Logger& logger, Language language, const ImageViewRGB32& frame
) const{
    if (language == Language::None){
        return NatureCheckerValue::UnableToDetect;
    }
    ImageViewRGB32 line = extract_box_reference(frame, m_box_nature);
    OCR::StringMatchResult result = NATURE_READER().read_substring(
        logger, language, line, MEMO_TEXT_FILTERS()
    );
    result.clear_beyond_log10p(NatureReader::MAX_LOG10P);
    if (result.results.size() != 1){
        return NatureCheckerValue::UnableToDetect;
    }
    return NATURE_CHECKER_VALUE_STRINGS().get_enum(result.results.begin()->second.token);
}


BdspGender SummaryReader::read_gender(Logger& logger, const ImageViewRGB32& frame) const{
    ImageViewRGB32 box = extract_box_reference(frame, m_box_gender);

    size_t blue_pixels = 0;
    size_t red_pixels = 0;
    for (size_t y = 0; y < box.height(); y++){
        for (size_t x = 0; x < box.width(); x++){
            uint32_t pixel = box.pixel(x, y);
            uint32_t red   = (pixel >> 16) & 0xff;
            uint32_t green = (pixel >> 8) & 0xff;
            uint32_t blue  = pixel & 0xff;
            if (blue > red + 40 && blue > green + 20){
                blue_pixels++;
            }else if (red > green + 100 && red > blue + 100){
                //  Not the yellow banner behind it, where red is about 50 above green.
                red_pixels++;
            }
        }
    }
    logger.debug("Gender symbol: " + std::to_string(blue_pixels) + " blue pixels, "
        + std::to_string(red_pixels) + " red.");
    if (blue_pixels == 0 && red_pixels == 0){
        return BdspGender::Genderless;
    }
    return blue_pixels > red_pixels ? BdspGender::Male : BdspGender::Female;
}


int16_t SummaryReader::read_stat(
    Logger& logger, const ImageViewRGB32& frame, const ImageFloatBox& box
) const{
    ImageViewRGB32 image = extract_box_reference(frame, box);
    int value = OCR::read_number_waterfill(logger, image, 0xff000000, 0xff808080);
    //  The lowest a stat other than HP can be is 4, at level 1.
    if (value < 4 || value > 999){
        return -1;
    }
    return (int16_t)value;
}


//  The total HP from the digits read for "current/total".
//  The number reader turns the slash into a 7, so "147/147" comes through as "1477147".
//  Sometimes the slash is dropped, and it comes through as "147147".
//  Returns -1 if the digits fit more than one total.
static int hp_total_from_digits(const std::string& digits){
    //  At full HP both sides match.
    size_t size = digits.size();
    int found = -1;
    if (size % 2 == 0 && digits.substr(0, size / 2) == digits.substr(size / 2)){
        found = std::stoi(digits.substr(size / 2));
    }else if (size % 2 == 1 && size >= 3 && digits[size / 2] == '7'
        && digits.substr(0, size / 2) == digits.substr(size / 2 + 1)
    ){
        //  "12712" could also be 12/712 with the slash dropped, but almost nothing has that much HP.
        return std::stoi(digits.substr(size / 2 + 1));
    }

    //  Every way to split it with the current HP below the total,
    //  and at most one digit shorter.
    for (size_t slash = 0; slash <= 1; slash++){
        for (size_t cut = 1; cut + slash < size; cut++){
            if (slash == 1 && digits[cut] != '7'){
                continue;
            }
            std::string current = digits.substr(0, cut);
            std::string total = digits.substr(cut + slash);
            if (current[0] == '0' || total[0] == '0' || total.size() > 3
                || current.size() > total.size() || total.size() - current.size() > 1
            ){
                continue;
            }
            int value = std::stoi(total);
            if (std::stoi(current) >= value){
                continue;
            }
            if (found >= 0 && found != value){
                return -1;
            }
            found = value;
        }
    }
    return found;
}


int16_t SummaryReader::read_hp_total(Logger& logger, const ImageViewRGB32& frame) const{
    ImageViewRGB32 image = extract_box_reference(frame, m_box_hp);
    int value = OCR::read_number_waterfill(logger, image, 0xff000000, 0xff808080);
    if (value < 0){
        return -1;
    }
    std::string digits = std::to_string(value);
    if (digits.size() < 2){
        //  Only the current HP came through, or nothing did. Either way the total is
        //  not in there.
        return -1;
    }
    int total = hp_total_from_digits(digits);
    if (total < 0){
        logger.warning("HP read as \"" + digits + "\", which could be more than one total.");
        return -1;
    }
    logger.debug("HP read as \"" + digits + "\", taking " + std::to_string(total)
        + " as the total.");
    //  The lowest HP can be is 11, at level 1.
    if (total < 11 || total > 999){
        return -1;
    }
    return (int16_t)total;
}


StatReads SummaryReader::read_stats(Logger& logger, const ImageViewRGB32& frame) const{
    StatReads ret;
    ret.hp      = read_hp_total(logger, frame);
    ret.attack  = read_stat(logger, frame, m_box_attack);
    ret.defense = read_stat(logger, frame, m_box_defense);
    ret.spatk   = read_stat(logger, frame, m_box_spatk);
    ret.spdef   = read_stat(logger, frame, m_box_spdef);
    ret.speed   = read_stat(logger, frame, m_box_speed);
    return ret;
}


bool SummaryReader::read_shiny(Logger& logger, const ImageViewRGB32& frame, bool& shiny) const{
    ImageViewRGB32 box = extract_box_reference(frame, m_box_shiny);
    size_t total = box.width() * box.height();
    if (total == 0){
        return false;
    }

    size_t red_pixels = 0;
    size_t white_pixels = 0;
    for (size_t y = 0; y < box.height(); y++){
        for (size_t x = 0; x < box.width(); x++){
            uint32_t pixel = box.pixel(x, y);
            uint32_t red   = (pixel >> 16) & 0xff;
            uint32_t green = (pixel >> 8) & 0xff;
            uint32_t blue  = pixel & 0xff;
            if (red > green + 60 && red > blue + 60){
                red_pixels++;
            }else if (red > 200 && green > 200 && blue > 200){
                white_pixels++;
            }
        }
    }
    double red_share = (double)red_pixels / total;
    double white_share = (double)white_pixels / total;
    logger.debug("Shiny sparkle: " + std::to_string(red_pixels) + " red pixels and "
        + std::to_string(white_pixels) + " white, of " + std::to_string(total) + ".");

    //  The sparkle sits on a white row, and moves right if there is no origin mark next to it.
    //  An origin mark can take up to about 25% of the box.
    //  If there is less white, this is not the first summary page, or it is still drawing.
    if (red_share + white_share < 0.70){
        return false;
    }
    //  The sparkle covers about 10% of the box.
    shiny = red_share > 0.05;
    return true;
}


namespace{

std::string stat_slug(int16_t value){
    return value < 0 ? "none" : std::to_string(value);
}
std::string nature_slug(NatureCheckerValue nature){
    return nature == NatureCheckerValue::UnableToDetect
        ? "none"
        : NATURE_CHECKER_VALUE_STRINGS().get_string(nature);
}
std::string gender_slug(BdspGender gender){
    switch (gender){
    case BdspGender::Male:
        return "male";
    case BdspGender::Female:
        return "female";
    case BdspGender::Genderless:
        return "genderless";
    }
    return "none";
}

//  Compare the values to the ones in the image's golden file, one per line.
//  The golden file of "<name>.png" is "_<name>.txt" in the same folder.
UnitTestResult check_golden_file(
    const std::string& image_path,
    const std::vector<std::string>& labels,
    const std::vector<std::string>& values
){
    Filesystem::Path path(UNIT_TEST_RESOURCE_PATH() + image_path);
    std::string golden_path = (path.parent_path() / ("_" + path.stem().string() + ".txt")).string();

    std::vector<std::string> targets;
    if (!load_slug_list(golden_path, targets)){
        return "Error: cannot load golden file " + golden_path + ".";
    }
    if (targets.size() != values.size()){
        return "Error: golden file " + golden_path + " has " + std::to_string(targets.size())
            + " values, expected " + std::to_string(values.size()) + ".";
    }
    for (size_t c = 0; c < values.size(); c++){
        TEST_RESULT_COMPONENT_EQUAL_STR(values[c], targets[c], labels[c]);
    }
    return true;
}

}


//  Pokemon Info
class Test_SummaryReaderPage1 : public ImageUnitTest{
public:
    Test_SummaryReaderPage1(const std::string& image)
        : ImageUnitTest("PokemonBDSP::SummaryReader - page1 - " + image, {image})
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope&, const std::vector<ImageRGB32>& images
    ) const override{
        SummaryReader reader;
        bool shiny = false;
        bool read = reader.read_shiny(logger, images[0], shiny);

        return check_golden_file(
            image_paths()[0],
            {"shiny"},
            {!read ? "none" : shiny ? "shiny" : "not-shiny"}
        );
    }
};


//  Trainer Memo
class Test_SummaryReaderPage2 : public ImageUnitTest{
public:
    Test_SummaryReaderPage2(const std::string& image)
        : ImageUnitTest("PokemonBDSP::SummaryReader - page2 - " + image, {image})
    {
        //  Plus the PaddleOCR (ONNX) recognition session and its working set.
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope&, const std::vector<ImageRGB32>& images
    ) const override{
        //  The filename ends with the language code.
        std::vector<std::string> words = parse_words(Filesystem::Path(image_paths()[0]).stem().string());
        Language language = words.empty() ? Language::None : language_code_to_enum(words.back());
        if (language == Language::None || language == Language::EndOfList){
            return "Error: filename must end with a language code.";
        }

        SummaryReader reader;
        bool shiny = false;
        if (reader.read_shiny(logger, images[0], shiny)){
            return "Error: this is not the first page, but the shiny sparkle was read.";
        }

        return check_golden_file(
            image_paths()[0],
            {"nature", "gender"},
            {
                nature_slug(reader.read_nature(logger, language, images[0])),
                gender_slug(reader.read_gender(logger, images[0])),
            }
        );
    }
};


//  Pokemon Skills
class Test_SummaryReaderPage3 : public ImageUnitTest{
public:
    Test_SummaryReaderPage3(const std::string& image)
        : ImageUnitTest("PokemonBDSP::SummaryReader - page3 - " + image, {image})
    {
        //  Plus the PaddleOCR (ONNX) recognition session and its working set.
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope&, const std::vector<ImageRGB32>& images
    ) const override{
        SummaryReader reader;
        bool shiny = false;
        if (reader.read_shiny(logger, images[0], shiny)){
            return "Error: this is not the first page, but the shiny sparkle was read.";
        }

        StatReads stats = reader.read_stats(logger, images[0]);
        return check_golden_file(
            image_paths()[0],
            {"hp", "attack", "defense", "spatk", "spdef", "speed"},
            {
                stat_slug(stats.hp),
                stat_slug(stats.attack),
                stat_slug(stats.defense),
                stat_slug(stats.spatk),
                stat_slug(stats.spdef),
                stat_slug(stats.speed),
            }
        );
    }
};


void add_tests_SummaryReader(UnitTestDatabase& database){
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/torterra_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/infernape_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/empoleon_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/kirlia_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/murkrow_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/magby_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/starly_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/gallade_eng.png");
    database.add<Test_SummaryReaderPage1>("PokemonBDSP/SummaryReader/Page1/azelf_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/torterra_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/infernape_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/empoleon_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/kirlia_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/murkrow_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/magby_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/starly_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/gallade_eng.png");
    database.add<Test_SummaryReaderPage2>("PokemonBDSP/SummaryReader/Page2/azelf_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/torterra_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/infernape_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/empoleon_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/kirlia_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/murkrow_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/magby_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/starly_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/gallade_eng.png");
    database.add<Test_SummaryReaderPage3>("PokemonBDSP/SummaryReader/Page3/azelf_eng.png");
}


}
}
}
