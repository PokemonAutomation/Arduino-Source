/*  Character Closeness Generator
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A developer program that generates the table of characters that look alike in one language.
 */

#ifndef PokemonAutomation_ComputerPrograms_CharacterClosenessGenerator_H
#define PokemonAutomation_ComputerPrograms_CharacterClosenessGenerator_H

#include "Common/Cpp/Options/PathOption.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "ComputerPrograms/ComputerProgram.h"

namespace PokemonAutomation{
namespace ComputerPrograms{


class CharacterClosenessGenerator_Descriptor : public ComputerProgramDescriptor{
public:
    CharacterClosenessGenerator_Descriptor();
};


//  Draws every character of the chosen language with the chosen font, compares every pair, and
//  writes two files to USER_FILE_PATH()/CharacterCloseness/:
//    - CharacterCloseness-<language code>.json: the close pairs and their scores. It is meant to be
//      copied to Packages/Resources/OCR/, for text matching to load.
//    - ClosestCharacters-<language code>.txt: the closest characters of each character, for a
//      person to check.
class CharacterClosenessGenerator : public ComputerProgramInstance{
public:
    using Descriptor = CharacterClosenessGenerator_Descriptor;
    CharacterClosenessGenerator();

    virtual void program(ProgramEnvironment& env, CancellableScope& scope) override;

private:
    OCR::LanguageOCROption LANGUAGE;
    PathOption FONT_PATH;
};


}
}
#endif
