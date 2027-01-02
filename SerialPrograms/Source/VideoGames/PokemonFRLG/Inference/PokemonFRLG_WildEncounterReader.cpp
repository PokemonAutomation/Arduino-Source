/*  Wild Encounter Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <vector>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Tests/ImageUnitTest.h"
#include "Tests/TestUtils.h"
#include "Pokemon/Inference/Pokemon_NameReader.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Settings.h"
#include "PokemonFRLG_WildEncounterReader.h"
#include "PokemonFRLG_OcrPreprocessing.h"
#include "PokemonFRLG_DigitReader.h"
namespace PokemonAutomation {
namespace NintendoSwitch {
namespace PokemonFRLG {


WildEncounterReader::WildEncounterReader(Color color)
    : m_box_name(0.075, 0.120, 0.260, 0.063) 
    , m_box_name_jpn(0.075, 0.120, 0.232, 0.063)
    // , m_box_level(0.325, 0.120, 0.092, 0.063)
    {}

void WildEncounterReader::make_overlays(VideoOverlaySet& items) const {
    const BoxOption& GAME_BOX = GameSettings::instance().GAME_BOX;
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_name));
    items.add(m_color, GAME_BOX.inner_to_outer(m_box_name_jpn));
    // items.add(m_color, GAME_BOX.inner_to_outer(m_box_level));
}

PokemonFRLG_WildEncounter WildEncounterReader::read_encounter(
    Logger& logger, Language language,
    const ImageViewRGB32& frame, 
    const std::set<std::string>& subset,
    double max_log10p
){
    const bool jpn = language == Language::Japanese;

    PokemonFRLG_WildEncounter encounter; 
    ImageViewRGB32 game_screen =
            extract_box_reference(frame, GameSettings::instance().GAME_BOX);

    ImageViewRGB32 name_box = extract_box_reference(game_screen, jpn ? m_box_name_jpn : m_box_name);

    //  The battle font has a dark core and a lighter shadow. Keeping both
    //  connected prevents the OCR from splitting strokes into extra letters.
    static const std::vector<OCR::TextColorRange> name_filters{
        {combine_rgb(0, 0, 0), combine_rgb(168, 168, 168)},
        {combine_rgb(0, 0, 0), combine_rgb(184, 184, 184)},
        {combine_rgb(0, 0, 0), combine_rgb(200, 200, 200)},
    };
    const ImageRGB32 name_ready = preprocess_for_ocr(name_box);

    OCR::StringMatchResult name_result;
    if (subset.empty()){
        name_result = Pokemon::PokemonNameReader::instance().read_substring(
            logger, language, name_ready, name_filters, 0.01, 0.50, max_log10p
        );
    }else{
        name_result = Pokemon::PokemonNameReader(subset).read_substring(
            logger, language, name_ready, name_filters, 0.01, 0.50, max_log10p
        );
    }

    if (!name_result.results.empty()){
        encounter.name = name_result.results.begin()->second.token;
    }else{
        logger.log("Failed to read species name.", COLOR_RED);
        if (GlobalSettings::instance().SAVE_DEBUG_IMAGES){
            name_box.save("DebugDumps/ocr_encounter_box.png");
            name_ready.save("DebugDumps/ocr_encounter_ready.png");
            game_screen.save("DebugDumps/ocr_encounter_frame.png");
        }
    }
    return encounter;
}


class Test_WildEncounterReader : public ImageUnitTest{
public:
    Test_WildEncounterReader(const std::string& image)
        : ImageUnitTest("PokemonFRLG::WildEncounterReader - " + image, {image})
    {
        //  Plus the PaddleOCR (ONNX) recognition session and its working set.
        m_memory += PADDLE_OCR_SINGLE_LINE_MEMORY_ESTIMATE;
    }

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        //  Filename: <language>_<species>[_<anything>...]
        const std::vector<std::string> words =
                parse_words(Filesystem::Path(image_paths()[0]).stem().string());
        if (words.size() < 2){
            return "Error: filename must be <language>_<species>[_<anything>...].";
        }

        const std::string& language_word = words[0];
        const std::string& target_species = words[1];

        Language language = language_code_to_enum(language_word);
        if (language == Language::None || language == Language::EndOfList){
            return "Error: invalid language word in filename: " + language_word;
        }

        const ImageRGB32& image = images[0];
        WildEncounterReader reader;
        PokemonFRLG_WildEncounter encounter =
                reader.read_encounter(logger, language, image, {});

        TEST_RESULT_COMPONENT_EQUAL_STR(encounter.name, target_species, "species");
        return true;
    };
};


void add_tests_WildEncounterReader(UnitTestDatabase& database){
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_articuno.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_chansey.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_chansey_dark.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_dragonair.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_heracross.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_ho-oh.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_kakuna.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_machop.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_pikachu.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_c.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_ex.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_h.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_j.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_n.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_p.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_qu.jpg");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/eng_unown_s.png");
    database.add<Test_WildEncounterReader>("PokemonFRLG/WildEncounterReader/fra_snorlax.jpg");
}


} //  namespace PokemonFRLG
} //  namespace NintendoSwitch
} //  namespace PokemonAutomation

