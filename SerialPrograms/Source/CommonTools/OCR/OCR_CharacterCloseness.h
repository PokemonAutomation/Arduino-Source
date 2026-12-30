/*  Character Closeness
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Measures how close two characters look, by comparing small images of them pixel by pixel.
 *  OCR sometimes reads an Asian character as one that looks like it, e.g. it reads "鋼" as "錮".
 *  A table of the close characters of a language lets text matching treat such a misread as a
 *  smaller error than an unrelated character.
 *
 *  OCR_CharacterRenderer.h draws the images this file compares.
 */

#ifndef PokemonAutomation_CommonTools_OCR_CharacterCloseness_H
#define PokemonAutomation_CommonTools_OCR_CharacterCloseness_H

#include <stddef.h>
#include <stdint.h>
#include <array>
#include <map>
#include <string>
#include <vector>

namespace PokemonAutomation{

class CancellableScope;
class JsonObject;
class UnitTestDatabase;

namespace OCR{


//  Width and height of a character image in pixels.
constexpr size_t CHARACTER_IMAGE_SIZE = 48;

//  A grayscale image of one character.
struct CharacterImage{
    char32_t character;
    //  The pixels row by row, from 0 (background) to 255 (fully covered by the character).
    std::array<uint8_t, CHARACTER_IMAGE_SIZE * CHARACTER_IMAGE_SIZE> pixels;
};


//  The close characters of each character, with their closeness score. The score ranges from 0
//  (no pixels in common) to 1 (same image).
//  Each close pair is in here twice, with the same score, e.g.
//      {U'鋼', {{U'錮', 0.92}, ...}} and {U'錮', {{U'鋼', 0.92}, ...}}
using CharacterClosenessTable = std::map<char32_t, std::map<char32_t, double>>;


//  Given the images of all the characters of one language, return the close characters of each.
//  A character with no close characters gets an empty entry.
//
//  The score of a pair is the intersection over union (IoU) of the pixels of their two blurred
//  images. A pair is close if its score is high enough, and one of the two characters is among
//  the closest characters of the other. The constants in the .cpp file set both limits.
//
//  This compares every pair on the normal computation thread pool. Throws
//  `OperationCancelledException` if `scope` is cancelled.
CharacterClosenessTable find_close_characters(
    CancellableScope& scope,
    const std::vector<CharacterImage>& character_images
);


//  Given a closeness table, return it as JSON, to be saved as a resource file for text matching.
//
//  The JSON maps a character to scores, and each score to all the characters with that score:
//      {
//          "鋼": {
//              "92": "錭錮餇",
//              "90": "鍘"
//          }
//      }
//  Scores are percentages, rounded to whole numbers. To keep the file small, a pair is only
//  listed under the character that has the smaller code point. The reader of the file needs to
//  add the other direction.
JsonObject character_closeness_to_json(const CharacterClosenessTable& closeness_table);


//  Given a closeness table, return a text for a person to check it. Each line has one character
//  and its closest characters, the closest first, e.g.
//      鋼: 錭 0.92, 綱 0.92, 錮 0.92, 銅 0.92
std::string make_closest_characters_list(const CharacterClosenessTable& closeness_table);


void add_tests_CharacterCloseness(UnitTestDatabase& database);


}
}
#endif
