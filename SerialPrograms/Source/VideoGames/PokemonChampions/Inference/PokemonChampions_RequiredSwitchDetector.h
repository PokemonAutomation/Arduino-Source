/*  Required Switch Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Detect the screen where you have to choose the next Pokemon: yours fainted, or it left because of
 *  U-turn, Emergency Exit, Eject Button, etc.
 *
 */

#ifndef PokemonAutomation_PokemonChampions_RequiredSwitchDetector_H
#define PokemonAutomation_PokemonChampions_RequiredSwitchDetector_H

namespace PokemonAutomation{

class ImageViewRGB32;
class UnitTestDatabase;
class VideoOverlaySet;

namespace NintendoSwitch{
namespace PokemonChampions{


//  Is the list of your Pokemon on the screen, with the panel that describes one of them?
bool detect_pokemon_list(const ImageViewRGB32& screen);

//  Is the list on the screen because you have to choose the next Pokemon?
//  You can also open the same screen yourself, to switch instead of using a move. Then there is a
//  "(B) Back" button at the bottom right, and this returns false.
bool detect_required_switch(const ImageViewRGB32& screen);

void make_required_switch_overlays(VideoOverlaySet& items);


void add_tests_RequiredSwitchDetector(UnitTestDatabase& database);


}
}
}
#endif
