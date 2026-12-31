/*  Sprite Matcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The menu sprites of the Pokemon, which the game also uses on the plates in battle, and the icons of
 *  the status conditions on these plates.
 */

#ifndef PokemonAutomation_PokemonChampions_SpriteMatcher_H
#define PokemonAutomation_PokemonChampions_SpriteMatcher_H

#include <initializer_list>
#include <string>
#include <vector>
#include "CommonTools/ImageMatch/ExactImageDictionaryMatcher.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


class SpriteMatcher : public ImageMatch::ExactImageDictionaryMatcher{
public:
    //  The first call of each one loads its sprites.

    //  The slugs are form slugs. The ones of shiny sprites have a suffix: see `matched_forms()`.
    static const SpriteMatcher& team_preview();
    //  Same, and the ones that a Pokemon only has during a battle, like Megas.
    static const SpriteMatcher& battle();
    //  The slugs are the ones of `STATUS_CONDITION_SLUGS()`.
    static const SpriteMatcher& status_icons();

private:
    //  `sheets`: the names of the files in Resources/PokemonChampions/, without the extension.
    SpriteMatcher(std::initializer_list<std::string> sheets);
};

//  The form slugs of these matches, from the closest one. The normal and shiny sprites of a form can both
//  be close: they count as one.
std::vector<std::string> matched_forms(const ImageMatch::ImageMatchResult& result);


}
}
}
#endif
