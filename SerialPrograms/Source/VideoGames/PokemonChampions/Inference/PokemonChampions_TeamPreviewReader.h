/*  Team Preview Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_TeamPreviewReader_H
#define PokemonAutomation_PokemonChampions_TeamPreviewReader_H

#include <array>
#include <string>
#include "CommonFramework/ImageTools/ImageBoxes.h"

namespace PokemonAutomation{

class ImageViewRGB32;
class Logger;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


constexpr size_t TEAM_PREVIEW_SLOTS = 6;


//  The opponent's slot boxes, from top to bottom.
//  Each box is the square the Pokemon's menu sprite is drawn in.
ImageFloatBox opponent_sprite_box(size_t slot);


//  Read the form slug of each of the opponent's Pokemon, using the sprites in
//  PokemonChampions/MenuSprites.png. A slot that can't be read is an empty string.
//  A shiny Pokemon is reported with the slug of its normal form.
std::array<std::string, TEAM_PREVIEW_SLOTS> read_opponent_team(
    Logger& logger,
    const ImageViewRGB32& screen
);

//  Is this the team preview screen? The sprites also tell, because other screens can have a "3" or a
//  "4" where read_battle_format() looks for it.
bool is_team_preview(Logger& logger, const ImageViewRGB32& screen);

//  Display name of a slug returned by read_opponent_team(), e.g. "Wash Rotom" or "Garchomp".
std::string champions_form_display_name(const std::string& slug);



void add_tests_TeamPreviewReader(UnitTestDatabase& database);


}
}
}
#endif
