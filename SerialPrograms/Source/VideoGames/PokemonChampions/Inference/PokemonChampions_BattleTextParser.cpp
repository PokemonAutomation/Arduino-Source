/*  Battle Text Parser
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <limits>
#include <mutex>
#include <numeric>
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonTools/OCR/OCR_StringNormalization.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

constexpr double IMPOSSIBLE = std::numeric_limits<double>::infinity();


//  The names of one type in one language: the normalized name, and its slug.
using Names = std::map<std::u32string, std::string>;

Names load_names(const JsonObject& json){
    Names ret;
    for (const auto& item : json){
        for (const JsonValue& name : item.second.to_array_throw()){
            std::u32string normalized = OCR::normalize_utf32(name.to_string_throw());
            if (!normalized.empty()){
                ret.emplace(std::move(normalized), item.first);
            }
        }
    }
    return ret;
}


struct NameMatch{
    double cost = IMPOSSIBLE;
    const std::string* slug = nullptr;
};
//  [start][end]: the closest name to this part of a text.
using NameMatches = std::vector<std::vector<NameMatch>>;

NameMatches match_names(const Names& names, const std::u32string& text){
    NameMatches ret(text.size() + 1, std::vector<NameMatch>(text.size() + 1));
    std::vector<size_t> distances;
    for (const auto& [name, slug] : names){
        //  Anything longer than this has too many wrong letters.
        const size_t max_length = name.size() + name.size() / 3 + 1;
        const size_t max_wrong_letters = std::max<size_t>(max_length / 4, 1);
        for (size_t start = 0; start < text.size(); start++){
            //  The Levenshtein distances between the name and the text from `start`, for each length.
            distances.resize(std::min(max_length, text.size() - start) + 1);
            std::iota(distances.begin(), distances.end(), (size_t)0);
            for (char32_t letter : name){
                size_t diagonal = distances[0]++;
                for (size_t c = 1; c < distances.size(); c++){
                    const size_t replaced = diagonal + (text[start + c - 1] == letter ? 0 : 1);
                    diagonal = distances[c];
                    distances[c] = std::min({replaced, distances[c] + 1, distances[c - 1] + 1});
                }
                if (*std::min_element(distances.begin(), distances.end()) > max_wrong_letters){
                    break;  //  The distances can only go up.
                }
            }
            for (size_t length = 1; length < distances.size(); length++){
                const size_t max_distance = length < 3 ? 0 : std::max<size_t>(length / 4, 1);
                const double cost = (double)distances[length];
                NameMatch& best = ret[start][start + length];
                if (distances[length] <= max_distance && cost < best.cost){
                    best = NameMatch{cost, &slug};
                }
            }
        }
    }
    return ret;
}


}


struct BattleTextParser::LanguageTexts{
    std::map<FieldEffect::Type, Names> field_effects;
};


namespace{


const JsonObject& field_effects_json(){
    static const JsonValue json = load_json_file(RESOURCE_PATH() + "PokemonChampions/BattleFieldEffects.json");
    return json.to_object_throw();
}


}


const EnumStringMap<FieldEffect::Type>& FIELD_EFFECT_TYPE_SLUGS(){
    static const EnumStringMap<FieldEffect::Type> database{
        {FieldEffect::Type::WEATHER,    "weather"},
        {FieldEffect::Type::TERRAIN,    "terrain"},
        {FieldEffect::Type::FIELD,      "field"},
        {FieldEffect::Type::SIDE,       "side"},
    };
    return database;
}


BattleTextParser::BattleTextParser() = default;
BattleTextParser::~BattleTextParser() = default;

const BattleTextParser& BattleTextParser::instance(){
    static const BattleTextParser parser;
    return parser;
}

const BattleTextParser::LanguageTexts& BattleTextParser::texts(Language language) const{
    std::lock_guard<Mutex> lg(m_lock);
    std::unique_ptr<const LanguageTexts>& texts = m_texts[language];
    if (texts){
        return *texts;
    }

    const std::string& code = language_data(language).code;

    auto ret = std::make_unique<LanguageTexts>();
    for (const auto& item : FIELD_EFFECT_TYPE_SLUGS()){
        const JsonObject& effects = field_effects_json().get_object_throw(item.second);
        ret->field_effects.emplace(item.first, load_names(effects.get_object_throw(code)));
    }

    texts = std::move(ret);
    return *texts;
}

std::optional<FieldEffect> BattleTextParser::parse_field_effect(Language language, const std::string& name) const{
    const std::u32string normalized = OCR::normalize_utf32(name);
    std::optional<FieldEffect> ret;
    double best = IMPOSSIBLE;
    for (const auto& item : texts(language).field_effects){
        const NameMatch match = match_names(item.second, normalized)[0][normalized.size()];
        if (match.cost < best){
            best = match.cost;
            ret = FieldEffect{item.first, *match.slug};
        }
    }
    return ret;
}



//  Read the name of every effect.
class Test_BattleTextParser_FieldEffects : public UnitTest{
public:
    Test_BattleTextParser_FieldEffects(Language language)
        : UnitTest("PokemonChampions::BattleTextParser - Field effects: " + language_data(language).name)
        , m_language(language)
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const std::string& code = language_data(m_language).code;
        for (const auto& type : FIELD_EFFECT_TYPE_SLUGS()){
            const JsonObject& effects = field_effects_json().get_object_throw(type.second).get_object_throw(code);
            for (const auto& item : effects){
                for (const JsonValue& name : item.second.to_array_throw()){
                    const std::optional<FieldEffect> effect = BattleTextParser::instance().parse_field_effect(
                        m_language, name.to_string_throw()
                    );
                    if (effect != FieldEffect{type.first, item.first}){
                        return "Expected \"" + item.first + "\" for \"" + name.to_string_throw()
                            + "\", received \"" + (effect ? effect->value : "") + "\"";
                    }
                }
            }
        }
        return true;
    }

private:
    const Language m_language;
};


void add_tests_BattleTextParser(UnitTestDatabase& database){
    for (Language language : {
        Language::English, Language::Japanese, Language::Spanish, Language::French, Language::German,
        Language::Italian, Language::Korean, Language::ChineseSimplified, Language::ChineseTraditional,
    }){
        database.add<Test_BattleTextParser_FieldEffects>(language);
    }
}



}
}
}
