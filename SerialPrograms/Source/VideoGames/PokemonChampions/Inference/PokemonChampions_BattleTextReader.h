/*  Battle Text Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Prepare the white text of a battle for the OCR.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleTextReader_H
#define PokemonAutomation_PokemonChampions_BattleTextReader_H


namespace PokemonAutomation{

class ImageRGB32;
class ImageViewRGB32;

namespace NintendoSwitch{
namespace PokemonChampions{


//  For the OCR: turn white text into black text on white, without what is behind the text.
//  This keeps the edges of the letters smooth. They are thin, so black and white isn't enough.
//  `min_level`: this and below is the background. `max_level`: this and above is the inside of a letter.
ImageRGB32 white_text_to_black(
    const ImageViewRGB32& image, bool allow_yellow = false,
    int min_level = 110, int max_level = 210
);


}
}
}
#endif
