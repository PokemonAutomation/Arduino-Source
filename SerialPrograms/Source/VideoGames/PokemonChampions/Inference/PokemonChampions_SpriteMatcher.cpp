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


SpriteMatcher::SpriteMatcher()
    : ExactImageDictionaryMatcher({1, 256})
{
    const SpriteDatabase sprites("PokemonChampions/MenuSprites.png", "PokemonChampions/MenuSprites.json");
    for (const auto& item : sprites){
        add(item.first, item.second.sprite.copy());
    }
}

const SpriteMatcher& SpriteMatcher::instance(){
    static const SpriteMatcher matcher;
    return matcher;
}


std::vector<std::string> matched_forms(const ImageMatch::ImageMatchResult& result){
    //  Shiny sprites are in the sprite sheet under the form slug followed by this.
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
