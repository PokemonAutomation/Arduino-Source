/*  Battle Text Parser
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Tell which name a text is, even if it has some OCR errors: it looks for the name that needs the fewest
 *  changes to become the text it is given. This is for the effects that the menus of a battle show, like
 *  the weather.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleTextParser_H
#define PokemonAutomation_PokemonChampions_BattleTextParser_H

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/EnumStringMap.h"
#include "CommonFramework/Language.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


//  Something that isn't about one Pokemon.
struct FieldEffect{
    enum class Type{
        WEATHER,
        TERRAIN,
        FIELD,      //  Trick Room, Gravity, ...
        SIDE,       //  Tailwind, Stealth Rock, ...
    };
    Type type;
    //  e.g. "snow" or "trick-room".
    std::string value;

    bool operator==(const FieldEffect&) const = default;
};
const EnumStringMap<FieldEffect::Type>& FIELD_EFFECT_TYPE_SLUGS();


//  Thread-safe.
class BattleTextParser{
public:
    static const BattleTextParser& instance();
    ~BattleTextParser();

    //  Read the name that a menu has for an effect, e.g. "Harsh Sunlight".
    //  Returns nothing if it isn't one that this knows.
    std::optional<FieldEffect> parse_field_effect(Language language, const std::string& name) const;

private:
    BattleTextParser();

    struct LanguageTexts;
    const LanguageTexts& texts(Language language) const;

    //  Loading a language takes some time, and programs only use one.
    mutable Mutex m_lock;
    mutable std::map<Language, std::unique_ptr<const LanguageTexts>> m_texts;
};


void add_tests_BattleTextParser(UnitTestDatabase& database);


}
}
}
#endif
