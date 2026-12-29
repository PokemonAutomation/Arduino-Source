/*  Stats Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonTools/Images/ImageFilter.h"
#include "CommonTools/OCR/OCR_NumberReader.h"
#include "Tests/ImageUnitTest.h"
#include "Tests/TestUtils.h"
#include "Pokemon/Inference/Pokemon_AbilityReader.h"
#include "Pokemon/Inference/Pokemon_NameReader.h"
#include "Pokemon/Inference/Pokemon_NatureReader.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Settings.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Tests.h"
#include "PokemonFRLG_StatsReader.h"
#include "PokemonFRLG_DigitReader.h"
#include "PokemonFRLG_OcrPreprocessing.h"

namespace PokemonAutomation {
namespace NintendoSwitch {
namespace PokemonFRLG {

StatsReader::StatsReader(Color color)
    : m_color(color), 
    m_box_nature(0.028976, 0.729610, 0.502487, 0.066639),
    m_box_level(0.058333, 0.120140, 0.092308, 0.069416),
    // m_box_name(0.163158, 0.122917, 0.262811, 0.066639),  // white text, top left
    m_box_name(0.688942, 0.223798, 0.292308, 0.075721),     //  black text, right side 
    m_box_gender(0.430769, 0.114423, 0.034615, 0.081731),
    m_box_hp(0.805274, 0.131247, 0.183790, 0.066639),
    m_box_attack(0.891000, 0.245089, 0.097607, 0.066639),
    m_box_defense(0.891000, 0.325612, 0.097607, 0.066639),
    m_box_sp_attack(0.891000, 0.406134, 0.097607, 0.066639),
    m_box_sp_defense(0.891000, 0.486657, 0.097607, 0.066639),
    m_box_speed(0.891000, 0.567180, 0.097607, 0.066639),
    m_box_ability(0.291, 0.812, 0.337, 0.080),
    m_box_nature_jpn(0.048718, 0.752884, 0.458205, 0.064423),
    m_box_level_jpn(0.060256, 0.116346, 0.124359, 0.075962),
    // m_box_name_jpn(0.176282, 0.114423, 0.257051, 0.077885),
    m_box_name_jpn(0.688942, 0.210577, 0.261538, 0.069231),
    m_box_gender_jpn(0.435256, 0.115384, 0.035256, 0.076923),
    m_box_hp_jpn(0.717165, 0.131662, 0.269632, 0.066876),
    m_box_attack_jpn(0.859615, 0.243269, 0.121795, 0.068269),
    m_box_defense_jpn(0.859615, 0.323792, 0.121795, 0.068269),
    m_box_sp_attack_jpn(0.859615, 0.404315, 0.121795, 0.068269),
    m_box_sp_defense_jpn(0.859615, 0.484838, 0.121795, 0.068269),
    m_box_speed_jpn(0.859615, 0.565361, 0.121795, 0.068269),
    m_box_ability_jpn(0.194, 0.826, 0.360, 0.078),
    m_box_level_spa(0.062179, 0.120140, 0.088462, 0.069416)
{}

void StatsReader::make_overlays(VideoOverlaySet &items) const {
    const BoxOption &GAME_BOX = GameSettings::instance().GAME_BOX;
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_nature));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_level));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_name));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_gender));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_hp));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_attack));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_defense));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_sp_attack));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_sp_defense));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_speed));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_ability));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_nature_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_level_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_name_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_gender_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_hp_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_attack_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_defense_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_sp_attack_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_sp_defense_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_speed_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_ability_jpn));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_level_spa));
}

bool StatsReader::read_name(
    Logger& logger, Language language,
    const ImageViewRGB32& game_screen,
    PokemonFRLG_Stats& stats,
    const std::set<std::string>& subset,
    bool save_debug_images
){
    const bool jpn = language == Language::Japanese;

    ImageViewRGB32 name_box = extract_box_reference(game_screen, jpn ? m_box_name_jpn : m_box_name);

    ImageRGB32 name_ready = preprocess_for_ocr(name_box);

    OCR::StringMatchResult result = subset.empty()
        ? Pokemon::PokemonNameReader::instance().read_substring(
            logger, language, name_ready, DARK_TEXT_FILTERS()
        )
        : Pokemon::PokemonNameReader(subset).read_substring(
            logger, language, name_ready, DARK_TEXT_FILTERS()
        );

    if (!result.results.empty()){
        stats.name = result.results.begin()->second.token;
        if (stats.name != "nidoran-f" && stats.name != "nidoran-m"){
            return true;
        }
        const std::string symbol_name = read_nidoran_symbol(preprocess_for_ocr(name_box, 3, 1), DARK_TEXT_FILTERS());
        if (!symbol_name.empty() && (subset.empty() || subset.contains(symbol_name))){
            stats.name = symbol_name;
        }
        return true;
    }
    logger.log("Failed to read species name.", COLOR_RED);
    if (save_debug_images){
        name_box.save("DebugDumps/ocr_name_box.png");
        name_ready.save("DebugDumps/ocr_name_ready.png");
    }
    return false;
}

void StatsReader::read_gender(
    Logger& logger, Language language,
    const ImageViewRGB32& game_screen,
    PokemonFRLG_Stats& stats,
    const std::set<std::string>& subset
){
    const bool jpn = language == Language::Japanese;

    //  Detect gender by comparing red vs blue pixels
    ImageViewRGB32 gender_box = extract_box_reference(game_screen, jpn ? m_box_gender_jpn : m_box_gender);

    const bool replace_color_within_range = false;
    const ImageRGB32 red_region = filter_rgb32_range(
        gender_box,
        combine_rgb(150, 0, 0), combine_rgb(255, 100, 100), Color(0), replace_color_within_range
    );
    const size_t num_red_pixels = image_stats(red_region).count;

    //  Blue from 150, not higher: darker capture cards show the male symbol's blue at ~155.
    const ImageRGB32 blue_region = filter_rgb32_range(
        gender_box,
        combine_rgb(0, 0, 150), combine_rgb(130, 130, 255), Color(0), replace_color_within_range
    );
    const size_t num_blue_pixels = image_stats(blue_region).count;

    const double threshold = gender_box.width() * gender_box.height() * 0.1;

    if (num_red_pixels > threshold){
        stats.gender = SummaryGender::Female;
        logger.log("Detected female gender.", COLOR_GREEN);
    }else if (num_blue_pixels > threshold){
        stats.gender = SummaryGender::Male;
        logger.log("Detected male gender.", COLOR_GREEN);
    }else{
        stats.gender = SummaryGender::Genderless;
        logger.log("No gender detected.", COLOR_GREEN);
    }
}

bool StatsReader::read_level(
    Logger& logger, Language language,
    const ImageViewRGB32& game_screen,
    PokemonFRLG_Stats& stats,
    const std::set<std::string>& subset,
    bool save_debug_images
){
    ImageViewRGB32 level_box = extract_box_reference(game_screen, 
        language == Language::Japanese ? m_box_level_jpn :
        language == Language::Spanish  ? m_box_level_spa :
                                         m_box_level
    );
    
    //  The level uses white text with dark shadow on a lilac background.
    //  The digit reader's binarizer captures pixels darker than the background
    //  but NOT the white text. This leaves the shadow outline fragmented into
    //  many small disconnected blobs.
    //  To solve this, we run a preprocess: convert bright-white text pixels to
    //  black so the binarizer merges text + shadow into one solid connected blob
    //  per digit.
    const uint8_t MIN_TEXT_CHANNEL = 175;
    ImageRGB32 preprocessed = level_box.scale_to(level_box.width(), level_box.height());
    for (size_t r = 0; r < level_box.height(); r++){
        for (size_t c = 0; c < level_box.width(); c++){
            Color pixel(level_box.pixel(c, r));
            // Try to detect lilac background first based on low green channel, 
            // replacing it with a darker lilac color (for matching the template)
            //  For other pixels, if it's bright it becomes black text. 
            if ((pixel.blue() > pixel.green() + 25) && (pixel.red() > pixel.green() + 15)){
                preprocessed.pixel(c, r) = (uint32_t)0xffd1b0f0; //  from template
            }else if (
                pixel.red() > MIN_TEXT_CHANNEL && pixel.green() > MIN_TEXT_CHANNEL && pixel.blue() > MIN_TEXT_CHANNEL
            ){
                //  Bright white texts. Turn them into black.
                preprocessed.pixel(c, r) = (uint32_t)0xff000000; //  Black
            }
        }
    }
    //  Use threshold 230 (not 175): lilac-background blob crops inherently
    //  give higher RMSD than yellow stat-box crops due to background colour.
    stats.level = read_digits_waterfill_template(
            logger, preprocessed, DigitTemplateType::LevelBox, 230,
            "levelDigit");
    //  log if it's an obviously bad read
    if (!stats.level.has_value() || stats.level.value_or(-1) < 2 || stats.level.value_or(-1) > 100){
        logger.log("Level OCR result out of range", COLOR_RED);
        if (save_debug_images){
            preprocessed.save("DebugDumps/ocr_level_preprocessed.png");
        }
        return false;
    }
    return true;

    //  Old approach: PaddleOCR

    // ImageRGB32 level_upscaled =
    //     level_box.scale_to(level_box.width() * 4, level_box.height() * 4);
    // ImageRGB32 level_ready(level_upscaled.width(), level_upscaled.height());
    // for (size_t r = 0; r < level_upscaled.height(); r++){
    //     for (size_t c = 0; c < level_upscaled.width(); c++){
    //         Color pixel(level_upscaled.pixel(c, r));
    //         // Try to detect lilac background first based on low green channel.
    //         // For other pixels, if it's very bright (white text) OR very dark (shadow),
    //         // it becomes black text. Otherwise, it becomes white background.
    //         if ((pixel.blue() > pixel.green() + 25) && (pixel.red() > pixel.green() + 15)){
    //             level_ready.pixel(c, r) = (uint32_t)0xffffffff; // White
    //         }else if ((pixel.red() > 200 && pixel.green() > 200 && pixel.blue() > 200) ||
    //                 (pixel.red() < 100 && pixel.green() < 100 && pixel.blue() < 100)){
    //             level_ready.pixel(c, r) = (uint32_t)0xff000000; // Black
    //         }else{
    //             level_ready.pixel(c, r) = (uint32_t)0xffffffff; // White
    //         }
    //     }
    // }
    // // Pass the binarized image to PaddleOCR
    // stats.level = OCR::read_number(logger, level_ready, language);
    // // log if it's an obviously bad read
    // if (!stats.level.has_value() || stats.level.value_or(-1) < 2 || stats.level.value_or(-1) > 100){
    //     logger.log("Level OCR result out of range", COLOR_RED);
    //     if (save_debug_images){
    //         level_upscaled.save("DebugDumps/ocr_level_upscaled.png");
    //         level_ready.save("DebugDumps/ocr_level_ready.png");
    //     }
    //     return false;
    // }
    // return true;
}

bool StatsReader::read_nature(
    Logger& logger, Language language,
    const ImageViewRGB32& game_screen,
    PokemonFRLG_Stats& stats,
    const std::set<std::string>& subset,
    bool save_debug_images
){
    const bool jpn = language == Language::Japanese;

    //  Read Nature (black text on white/beige).
    const static Pokemon::NatureReader reader("PokemonFRLG/NatureCheckerOCR.json");
    ImageViewRGB32 nature_raw = extract_box_reference(game_screen, jpn ? m_box_nature_jpn : m_box_nature);

    ImageRGB32 nature_ready = preprocess_for_ocr(nature_raw);

    OCR::StringMatchResult nature_result = reader.read_substring(
        logger, language, nature_ready, DARK_TEXT_FILTERS()
    );

    if (!nature_result.results.empty()){
        stats.nature = nature_result.results.begin()->second.token;
        return true;
    }
    logger.log("Unable to detect Nature.", COLOR_RED);
    if (save_debug_images){
        nature_raw.save("DebugDumps/ocr_nature_failed_raw.png");
        nature_ready.save("DebugDumps/ocr_nature_failed_ready.png");
    }
    return false;
}

void StatsReader::read_page1(
    Logger& logger, Language language,
    const ImageViewRGB32& frame,
    PokemonFRLG_Stats& stats,
    const std::set<std::string>& subset
){
    const bool save_debug_images = GlobalSettings::instance().SAVE_DEBUG_IMAGES;
    ImageViewRGB32 game_screen =
            extract_box_reference(frame, GameSettings::instance().GAME_BOX);

    bool success = read_name(logger, language, game_screen, stats, subset, save_debug_images);
    success = read_level(logger, language, game_screen, stats, subset, save_debug_images) && success;
    success = read_nature(logger, language, game_screen, stats, subset, save_debug_images) && success;

    read_gender(logger, language, game_screen, stats, subset);

    if (!success && save_debug_images){
        frame.save("DebugDumps/ocr_page1_failed_frame.png");
    }
}

bool StatsReader::read_ability(
    Logger& logger, Language language,
    const ImageViewRGB32& game_screen,
    PokemonFRLG_Stats& stats
) const{
    static const Pokemon::AbilityReader reader;
    const ImageFloatBox& box = language == Language::Japanese ? m_box_ability_jpn : m_box_ability;
    const ImageRGB32 ability_ready = preprocess_for_ocr(extract_box_reference(game_screen, box));
    OCR::StringMatchResult result = reader.read_substring(logger, language, ability_ready, DARK_TEXT_FILTERS());
    if (!result.results.empty()){
        stats.ability = result.results.begin()->second.token;
        return true;
    }

    stats.ability.clear();
    logger.log("Failed to read ability.", COLOR_RED);
    return false;
}

void StatsReader::read_page2(
    Logger& logger, Language language,
    const ImageViewRGB32& frame, PokemonFRLG_Stats& stats
){
    const bool jpn = language == Language::Japanese;

    ImageViewRGB32 game_screen =
            extract_box_reference(frame, GameSettings::instance().GAME_BOX);

    auto read_stat = [&](const ImageFloatBox& box, const std::string& name, bool& failed){
        ImageViewRGB32 stat_region = extract_box_reference(game_screen, box);

        //  waterfill segmentation + template matching against the PokemonFRLG/Digits/0-9.png templates.
        int stat = read_digits_waterfill_template(logger, stat_region, DigitTemplateType::StatBox);
        //  log impossible values or failed reads
        if (name != "hp" && (stat < 1 || stat > 614)){ //  614 comes from a max Def Shuckle
            logger.log("OCR result for " + name + " out of range: " + std::to_string(stat), COLOR_RED);
            if (GlobalSettings::instance().SAVE_DEBUG_IMAGES){
                stat_region.save("DebugDumps/ocr_" + name + "_failed_raw.png");
            }
            failed = true;
        }
        return stat;


        // // PaddleOCR path (original): preprocess then per-digit waterfill OCR.
        // // Dark text [0..190] -> black. Threshold at 190 captures the
        // // blurred gap pixels between segments, making bridges thicker.
        // // Not higher than 190 to avoid capturing yellow bg edge noise.
        // ImageRGB32 ocr_ready = preprocess_for_ocr(
        //     stat_region, name, 7, 2, true,
        //     combine_rgb(0, 0, 0), combine_rgb(190, 190, 190)
        // );

        // // Waterfill isolates each digit -> per-char SINGLE_CHAR OCR.
        // int stat = OCR::read_number_waterfill(
        //     logger, ocr_ready, 0xff000000,
        //     0xff808080
        // );
        // // log impossible values or failed reads
        // if (name != "hp" && (stat < 1 || stat > 614)){ // 614 comes from a max Def Shuckle
        //     logger.log("OCR result for " + name + " out of range: " + std::to_string(stat), COLOR_RED);
        //     if (GlobalSettings::instance().SAVE_DEBUG_IMAGES){
        //         stat_region.save("DebugDumps/ocr_" + name + "_failed_raw.png");
        //         ocr_ready.save("DebugDumps/ocr_" + name + "_failed_ready.png");
        //     }
        //     failed = true;
        // }
        // return stat;
    };

    auto read_hp = [&](const ImageFloatBox& box, bool& failed){
        //  this captures the current HP, "/", and total HP
        int res = read_stat(box, "hp", failed);

        //  check for wrong numbers of digits to remove the "/"
        //  since hp will always be a 2 or 3 digit number.
        //  Be warned: "/" is usually ignored entirely, but is sometimes detected as 2.
        //  Current HP can be anything between 0 and the total
        std::string res_str = std::to_string(res);

        //  >5 digits unambiguously indicates the total HP should be 3 read digits
        //  For non-fainted Pokemon (a leading 0 would throw things off), 3 read digits unambiguously indicates the total HP should be 2 digits
        //  4-5 read digits is ambiguous:
        //      case 1: a 3-digit total where the "/" is included and current HP is one digit       (5 digits read)
        //      case 2: a 2-digit total where the "/" is included and the current HP is two digits  (5 digits read)
        //      case 3: a 3-digit total where the "/" is dropped and the current HP is one digit    (4 digits read)
        //      case 4: a 2-digit total where the "/" is dropped and the current HP is two digits   (4 digits read)
        //  This will assume a 2-digit HP total in case of ambiguity, consistent with a Pokemon at full HP
        if (res_str.size() > 5){ 
            res = std::stoi(res_str.substr(res_str.size() - 3));
        }else if (res_str.size() > 2){ 
            res = std::stoi(res_str.substr(res_str.size() - 2));
        }
        //  log impossible values or failed reads
        if (res < 1 || res > 714){ //  714 comes from a max HP Blissey
            logger.log("OCR result for HP out of range: " + std::to_string(res), COLOR_RED);
            if (GlobalSettings::instance().SAVE_DEBUG_IMAGES){
                ImageViewRGB32 stat_region = extract_box_reference(game_screen, box);
                stat_region.save("DebugDumps/ocr_hp_failed_raw.png");
            }
            failed = true;
        }
        return res;
    };

    auto assign_stat = [](std::optional<unsigned>& field, int value){
        if (value != -1){
            field = static_cast<unsigned>(value);
        }
    };

    bool failed = false;
    assign_stat(stats.hp, read_hp(jpn ? m_box_hp_jpn : m_box_hp, failed));
    assign_stat(stats.attack, read_stat(jpn ? m_box_attack_jpn : m_box_attack, "attack", failed));
    assign_stat(stats.defense, read_stat(jpn ? m_box_defense_jpn : m_box_defense, "defense", failed));
    assign_stat(stats.sp_attack, read_stat(jpn ? m_box_sp_attack_jpn : m_box_sp_attack, "spatk", failed));
    assign_stat(stats.sp_defense, read_stat(jpn ? m_box_sp_defense_jpn : m_box_sp_defense, "spdef", failed));
    assign_stat(stats.speed, read_stat(jpn ? m_box_speed_jpn : m_box_speed, "speed", failed));
    failed = !read_ability(logger, language, game_screen, stats) || failed;

    if (failed && GlobalSettings::instance().SAVE_DEBUG_IMAGES){
        frame.save("DebugDumps/ocr_page2_failed_frame.png");
    }
}


namespace{

std::string number_slug(const std::optional<unsigned>& value){
    return value.has_value() ? std::to_string(*value) : "none";
}
std::string text_slug(const std::string& value){
    return value.empty() ? "none" : value;
}
std::string gender_slug(const std::optional<SummaryGender>& gender){
    if (!gender.has_value()){
        return "none";
    }
    switch (*gender){
    case SummaryGender::Male:
        return "male";
    case SummaryGender::Female:
        return "female";
    case SummaryGender::Genderless:
        return "genderless";
    }
    return "none";
}

UnitTestResult language_from_filename(const std::string& image_path, Language& language){
    const std::vector<std::string> words = parse_words(Filesystem::Path(image_path).stem().string());
    if (words.empty()){
        return "Error: filename must end with a language code.";
    }
    language = language_code_to_enum(words.back());
    if (language == Language::None || language == Language::EndOfList){
        return "Error: invalid language word in filename: " + words.back();
    }
    return true;
}

}


class Test_StatsReaderPage1 : public ImageUnitTest{
public:
    Test_StatsReaderPage1(const std::string& image)
        : ImageUnitTest("PokemonFRLG::StatsReader - page1 - " + image, {image})
    {
        //  Plus the PaddleOCR (ONNX) recognition session and its working set.
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        Language language = Language::None;
        UnitTestResult parsed = language_from_filename(image_paths()[0], language);
        if (parsed.result != UnitTestResult::PASSED){
            return parsed;
        }

        const ImageRGB32& image = images[0];
        StatsReader reader;
        PokemonFRLG_Stats stats;
        reader.read_page1(logger, language, image, stats);

        return check_against_golden_file(
            UNIT_TEST_RESOURCE_PATH() + image_paths()[0],
            {"name", "level", "gender", "nature"},
            {
                text_slug(stats.name),
                number_slug(stats.level),
                gender_slug(stats.gender),
                text_slug(stats.nature),
            }
        );
    };
};


class Test_StatsReaderPage2 : public ImageUnitTest{
public:
    Test_StatsReaderPage2(const std::string& image)
        : ImageUnitTest("PokemonFRLG::StatsReader - page2 - " + image, {image})
    {
        //  Plus the PaddleOCR (ONNX) recognition session and its working set.
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        Language language = Language::None;
        UnitTestResult parsed = language_from_filename(image_paths()[0], language);
        if (parsed.result != UnitTestResult::PASSED){
            return parsed;
        }

        const ImageRGB32& image = images[0];
        StatsReader reader;
        PokemonFRLG_Stats stats;
        reader.read_page2(logger, language, image, stats);

        //  Golden files store one whitespace-free value per line.
        std::string ability = text_slug(stats.ability);
        std::replace(ability.begin(), ability.end(), ' ', '-');

        return check_against_golden_file(
            UNIT_TEST_RESOURCE_PATH() + image_paths()[0],
            {"hp", "attack", "defense", "spatk", "spdef", "speed", "ability"},
            {
                number_slug(stats.hp),
                number_slug(stats.attack),
                number_slug(stats.defense),
                number_slug(stats.sp_attack),
                number_slug(stats.sp_defense),
                number_slug(stats.speed),
                ability,
            }
        );
    };
};


void add_tests_StatsReader(UnitTestDatabase& database){
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/bulbasaur_1_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/bulbasaur_2_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/bulbasaur_3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/bulbasaur_4_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/bulbasaur_1_fra.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/bulbasaur_1_jpn.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/abra_1_deu.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/deoxys_1_jpn.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/horsea_1_deu.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/horsea_2_deu.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/horsea_3_deu.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/magikarp_1_spa.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/moltres_1_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/nidoran_m_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/pidgey_1_ita.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_c_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_ex_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_h_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_j_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_n_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_p_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/unown_qu_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/venonat_4k_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/arbok_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/arcanine_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/blastoise_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/butterfree_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/diglett_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/dragonite_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/dragonite_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/ekans_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/exeggcute_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/fearow_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/gengar_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/geodude_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/gloom_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/golbat_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/machoke_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/magmar_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/magnemite_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/magneton_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/mantine_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/mewtwo_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/mr-mime_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/nidoking_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/nidoqueen_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/onix_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/parasect_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/pidgeotto_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/psyduck_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/raichu_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/rhydon_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/sneasel_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/snorlax_hd60pro_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/swinub_usb3_eng.png");
    database.add<Test_StatsReaderPage1>("PokemonFRLG/StatsReader/Page1/weedle_hd60pro_eng.png");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/abra_1_deu.png");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/deoxys_1_jpn.png");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/mewtwo_1_spa.png");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/nidoranf_1_eng.jpg");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/raikou_1_eng.png");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/raikou_2_eng.png");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/venonat_1_eng.jpg");
    database.add<Test_StatsReaderPage2>("PokemonFRLG/StatsReader/Page2/scyther_1_eng.png");
}


} //  namespace PokemonFRLG
} //  namespace NintendoSwitch
} //  namespace PokemonAutomation

