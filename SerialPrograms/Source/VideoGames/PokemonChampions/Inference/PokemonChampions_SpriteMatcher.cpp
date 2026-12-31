/*  Sprite Matcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <string_view>
#include "CommonTools/Resources/SpriteDatabase.h"
#include "PokemonChampions_SpriteMatcher.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


SpriteMatcher::SpriteMatcher(std::initializer_list<std::string> sheets)
    : ExactImageDictionaryMatcher({1, 256})
{
    for (const std::string& sheet : sheets){
        const std::string path = "PokemonChampions/" + sheet;
        const SpriteDatabase sprites((path + ".png").c_str(), (path + ".json").c_str());
        for (const auto& item : sprites){
            add(item.first, item.second.sprite.copy());
        }
    }
}

const SpriteMatcher& SpriteMatcher::team_preview(){
    static const SpriteMatcher matcher{"MenuSprites"};
    return matcher;
}
const SpriteMatcher& SpriteMatcher::battle(){
    static const SpriteMatcher matcher{"MenuSprites", "BattleFormSprites"};
    return matcher;
}
const SpriteMatcher& SpriteMatcher::status_icons(){
    static const SpriteMatcher matcher{"StatusIcons"};
    return matcher;
}


std::vector<std::string> matched_forms(const ImageMatch::ImageMatchResult& result){
    //  Shiny sprites are in the sprite sheets under the form slug followed by this.
    constexpr std::string_view SHINY_SUFFIX = "-shiny";

    std::vector<std::string> forms;
    for (const auto& item : result.results){
        std::string slug = item.second;
        if (slug.ends_with(SHINY_SUFFIX)){
            slug.resize(slug.size() - SHINY_SUFFIX.size());
        }
        if (std::find(forms.begin(), forms.end(), slug) == forms.end()){
            forms.emplace_back(std::move(slug));
        }
    }
    return forms;
}


}
}
}
