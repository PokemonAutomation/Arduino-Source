/*  Sprite Matcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The menu sprites of the Pokemon.
 */

#ifndef PokemonAutomation_PokemonChampions_SpriteMatcher_H
#define PokemonAutomation_PokemonChampions_SpriteMatcher_H

#include <string>
#include <vector>
#include "CommonTools/ImageMatch/ExactImageDictionaryMatcher.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


//  The slugs are form slugs. The ones of shiny sprites have a suffix: see `matched_forms()`.
class SpriteMatcher : public ImageMatch::ExactImageDictionaryMatcher{
public:
    //  The first call loads the sprites.
    static const SpriteMatcher& instance();

private:
    SpriteMatcher();
};

//  The form slugs of these matches, from the closest one. The normal and shiny sprites of a form can both
//  be close: they count as one.
std::vector<std::string> matched_forms(const ImageMatch::ImageMatchResult& result);


}
}
}
#endif
