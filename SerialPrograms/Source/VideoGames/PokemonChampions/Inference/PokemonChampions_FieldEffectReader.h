/*  Field Effect Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read the line at the top left of the screen while you choose what to do, e.g. "Snow   4/5".
 *  It shows the weather, the terrain, and the effects on the whole field and on your side, one after
 *  the other. Each one stays for about 3 seconds. It starts over when you open another menu.
 *
 */

#ifndef PokemonAutomation_PokemonChampions_FieldEffectReader_H
#define PokemonAutomation_PokemonChampions_FieldEffectReader_H

#include <optional>
#include <string>
#include <vector>
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/BinaryImage.h"
#include "CommonFramework/Language.h"
#include "PokemonChampions_BattleTextParser.h"
#include "PokemonChampions_BattleTextReader.h"

namespace PokemonAutomation{

class Logger;
class ImageViewRGB32;
class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


struct FieldEffectTurns{
    FieldEffect effect;
    //  How many turns are left, with this one. 0 if the line doesn't say.
    int turns = 0;
    //  How many turns it lasts in total.
    int total_turns = 0;

    bool operator==(const FieldEffectTurns&) const = default;

    //  e.g. "weather snow: 4/5"
    std::string to_str() const;
};

ImageFloatBox field_effect_box();

//  Returns nothing if there is no effect on the screen, or if it is fading in or out.
std::optional<FieldEffectTurns> read_field_effect(
    Logger& logger, Language language, const ImageViewRGB32& screen
);


void add_tests_FieldEffectReader(UnitTestDatabase& database);


}
}
}
#endif
