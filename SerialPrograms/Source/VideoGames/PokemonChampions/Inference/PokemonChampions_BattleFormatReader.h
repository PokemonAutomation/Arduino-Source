/*  Battle Format Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_BattleFormatReader_H
#define PokemonAutomation_PokemonChampions_BattleFormatReader_H

#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"

namespace PokemonAutomation{

class ImageViewRGB32;
class Logger;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


enum class BattleFormat{
    UNKNOWN,
    SINGLES,
    DOUBLES,
};

//  Display name of the format: "Singles", "Doubles" or "(unknown)".
std::string battle_format_name(BattleFormat format);

//  Slug of the format, as used in URLs: "singles", "doubles" or an empty string if unknown.
std::string battle_format_slug(BattleFormat format);


//  The last digit of the counter on the button below your own team, e.g. the 3 of "0/3".
ImageFloatBox pokemon_to_select_box();

//  Read the battle format from the number of Pokemon to select: 3 in singles, 4 in doubles.
//  This doesn't depend on the game language.
//  Returns BattleFormat::UNKNOWN if the counter can't be read.
BattleFormat read_battle_format(Logger& logger, const ImageViewRGB32& screen);



void add_tests_BattleFormatReader(UnitTestDatabase& database);


}
}
}
#endif
