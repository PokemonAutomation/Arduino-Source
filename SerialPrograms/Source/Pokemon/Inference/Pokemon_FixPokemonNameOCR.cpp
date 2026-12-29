/*  Fix Pokemon Name OCR
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <thread>
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "CommonFramework/Tools/ProgramEnvironment.h"
#include "CommonTools/OCR/OCR_FixSession.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "Pokemon/Resources/Pokemon_PokemonSlugs.h"
#include "Pokemon_NameReader.h"
#include "Pokemon_FixPokemonNameOCR.h"

namespace PokemonAutomation{
namespace Pokemon{


FixPokemonNameOCR_Descriptor::FixPokemonNameOCR_Descriptor()
    : ComputerProgramDescriptor(
        "PokemonSwSh:FixPokemonNameOCR",
        STRING_POKEMON, "Fix " + STRING_POKEMON + " Name OCR",
        "",
        "Run OCR on labeled screenshots of " + STRING_POKEMON + " names and save a dictionary "
        "with the misread names added as extra spellings.",
        PanelQualityStanding::DEVELOPER
    )
{}



FixPokemonNameOCR::FixPokemonNameOCR()
    : DIRECTORY(
        false,
        "<b>Labeled Screenshot Directory:</b> (Relative to \"TrainingData/\")",
        LockMode::LOCK_WHILE_RUNNING,
        "PokemonNameOCR/",
        "PokemonNameOCR/"
    )
    , THREADS(
        "<b>Worker Threads:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        std::thread::hardware_concurrency()
    )
{
    PA_ADD_OPTION(DIRECTORY);
    PA_ADD_OPTION(MODE);
    PA_ADD_OPTION(THREADS);
}


void FixPokemonNameOCR::program(ProgramEnvironment& env, CancellableScope& scope){
    if (MODE == FixOCRMode::GENERATE_BASELINE){
        for (int c = (int)Language::English; c < (int)Language::EndOfList; c++){
            Language language = (Language)c;

            JsonObject json;

            for (const std::string& slug : NATIONAL_DEX_SLUGS()){
                JsonArray array;
                array.push_back(get_pokemon_name(slug).display_name(language));
                json[slug] = std::move(array);
            }

            json.dump("PokemonOCR-" + language_data(language).code + ".json");
        }
        return;
    }

    //  The baseline has all the real names (current and old), but no OCR misreads.
    //  Keeping only the first candidate from Pokemon/PokemonNameOCR/ would mean to
    // break Pokémon having several names due to renaming
    //  https://bulbapedia.bulbagarden.net/wiki/List_of_Chinese_Pok%C3%A9mon_names#Changes
    const std::string ocr_json_directory = MODE == FixOCRMode::INCREMENTAL
        ? "Pokemon/PokemonNameOCR/"
        : "Pokemon/PokemonNameOCR-baseline/";

    OCR::OCRFixSession session(env.logger(), scope, DIRECTORY);
    session.generate_large_dictionary(
        ocr_json_directory,
        "PokemonOCR-",
        THREADS,
        OCR::BLACK_OR_WHITE_TEXT_FILTERS(),
        PokemonNameReader::MAX_LOG10P + 1.0,
        PokemonNameReader::MAX_LOG10P_SPREAD
    );
}


}
}

