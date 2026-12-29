/*  Character Closeness Generator
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Filesystem/FileIO.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Strings/Unicode.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonTools/OCR/OCR_CharacterCloseness.h"
#include "CommonTools/OCR/OCR_CharacterRenderer.h"
#include "ComputerPrograms_CharacterClosenessGenerator.h"

namespace PokemonAutomation{
namespace ComputerPrograms{

namespace{


//  Given a language, return all its Asian characters.
//  They come from RESOURCE_PATH()/OCR/AsianCharacters-<language code>.txt, which has one character
//  per line. Throws `FileException` if it can't read the file.
std::u32string load_asian_characters(Language language){
    const std::string file_text = file_to_string(
        RESOURCE_PATH() + "OCR/AsianCharacters-" + language_data(language).code + ".txt"
    );
    std::u32string characters;
    for (char32_t character : utf8_to_utf32(file_text)){
        if (character != U'\n' && character != U'\r'){
            characters += character;
        }
    }
    return characters;
}


}   //  namespace



CharacterClosenessGenerator_Descriptor::CharacterClosenessGenerator_Descriptor()
    : ComputerProgramDescriptor(
        "CharacterClosenessGenerator",
        "Nintendo Switch",
        "Character Closeness Generator",
        "",
        "Generate the table of characters that look alike in one language, for OCR text matching.",
        PanelQualityStanding::DEVELOPER
    )
{}


CharacterClosenessGenerator::CharacterClosenessGenerator()
    : LANGUAGE(
        "<b>Language:</b>",
        {
            Language::Japanese,
            Language::ChineseSimplified,
            Language::ChineseTraditional,
        },
        LockMode::LOCK_WHILE_RUNNING
    )
    , FONT_PATH(
        "<b>Font File:</b><br>"
        "Use a font made for the chosen language, as the languages draw some characters differently.",
        LockMode::LOCK_WHILE_RUNNING,
        "",
        "*.otf *.ttf",
        "NotoSansCJKsc-Medium.otf"
    )
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(FONT_PATH);
}


void CharacterClosenessGenerator::program(ProgramEnvironment& env, CancellableScope& scope){
    const std::string& language_code = language_data(LANGUAGE).code;
    const std::u32string characters = load_asian_characters(LANGUAGE);

    env.log("Drawing " + tostr_u_commas(characters.size()) + " characters...");
    const OCR::RenderedCharacters rendered_characters = OCR::render_characters(
        env.logger(), scope, FONT_PATH, characters
    );
    const std::u32string& missing_characters = rendered_characters.missing_characters;
    if (!missing_characters.empty()){
        env.log(
            "The font lacks " + tostr_u_commas(missing_characters.size()) +
            " characters. They won't be in the table: " + utf32_to_str(missing_characters),
            COLOR_RED
        );
    }

    env.log("Comparing every pair...");
    const OCR::CharacterClosenessTable closeness_table = OCR::find_close_characters(
        scope, rendered_characters.images
    );

    const std::string output_folder = USER_FILE_PATH() + "CharacterCloseness/";
    Filesystem::create_directories(output_folder);

    const std::string table_path = output_folder + "CharacterCloseness-" + language_code + ".json";
    //  With the default indent of 4, a fifth of the file would be spaces.
    const int json_indent = 1;
    OCR::character_closeness_to_json(closeness_table).dump(table_path, json_indent);
    env.log("Saved the closeness table to: " + table_path);

    const std::string list_path = output_folder + "ClosestCharacters-" + language_code + ".txt";
    string_to_file(list_path, OCR::make_closest_characters_list(closeness_table));
    env.log("Saved the closest characters to: " + list_path);
}


}
}
