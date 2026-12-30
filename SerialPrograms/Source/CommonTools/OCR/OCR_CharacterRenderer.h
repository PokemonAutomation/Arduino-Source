/*  Character Renderer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Draws characters from a font file into small images. OCR_CharacterCloseness.h compares them.
 */

#ifndef PokemonAutomation_CommonTools_OCR_CharacterRenderer_H
#define PokemonAutomation_CommonTools_OCR_CharacterRenderer_H

#include <string>
#include <vector>
#include "OCR_CharacterCloseness.h"

namespace PokemonAutomation{

class CancellableScope;
class Logger;

namespace OCR{


//  The result of `render_characters()`.
struct RenderedCharacters{
    //  The images of the characters that the font has, in the order they were given.
    std::vector<CharacterImage> images;
    //  The characters that the font lacks.
    std::u32string missing_characters;
};

//  Given a font file (.otf or .ttf) and a list of characters, draw each character with that font.
//
//  This uses only the given file. Qt normally draws a character that the font lacks with another
//  installed font. Such an image would make a pair of characters look more different than it is,
//  so this function returns those characters in `missing_characters` instead.
//
//  Throws `FileException` if it can't read the file, `UserSetupError` if the file is not a font or
//  is a collection of fonts, and `OperationCancelledException` if `scope` is cancelled.
RenderedCharacters render_characters(
    Logger& logger, CancellableScope& scope,
    const std::string& font_path,
    const std::u32string& characters
);


}
}
#endif
