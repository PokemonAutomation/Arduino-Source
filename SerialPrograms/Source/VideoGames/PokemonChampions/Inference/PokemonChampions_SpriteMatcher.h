/*  Sprite Matcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The menu sprites of the Pokemon, and the icons of the status conditions in battle.
 */

#ifndef PokemonAutomation_PokemonChampions_SpriteMatcher_H
#define PokemonAutomation_PokemonChampions_SpriteMatcher_H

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
    //  The slugs are the ones of `STATUS_CONDITION_SLUGS()`.
    static const SpriteMatcher& status_icons();

private:
    //  `sheet`: the name of the files in Resources/PokemonChampions/, without the extension.
    SpriteMatcher(const std::string& sheet);
};

//  The form slugs of these matches, from the closest one. The normal and shiny sprites of a form can both
//  be close: they count as one.
std::vector<std::string> matched_forms(const ImageMatch::ImageMatchResult& result);


}
}
}
#endif
