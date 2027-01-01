/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the battle message at the bottom of the screen, e.g. "It's super effective!".
 *  See `BattleTextParser` for what it is turned into.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleTextReader_H
#define PokemonAutomation_PokemonChampions_BattleTextReader_H

#include <optional>
#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/Language.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{

class Logger;
class ImageRGB32;
class ImageViewRGB32;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  For the OCR: turn white text into black text on white, without what is behind the text.
//  This keeps the edges of the letters smooth. They are thin, so black and white isn't enough.
//  `min_level`: this and below is the background. `max_level`: this and above is the inside of a letter.
ImageRGB32 white_text_to_black(
    const ImageViewRGB32& image, bool allow_yellow = false,
    int min_level = 110, int max_level = 210
);


//  Read the message that is on the screen.
//  Returns nothing if there is no text, or if it isn't a battle message.
std::optional<BattleEvent> read_battle_text(
    Logger& logger, Language language,
    const ImageViewRGB32& screen
);


void add_tests_BattleTextReader(UnitTestDatabase& database);


}
}
}
#endif
