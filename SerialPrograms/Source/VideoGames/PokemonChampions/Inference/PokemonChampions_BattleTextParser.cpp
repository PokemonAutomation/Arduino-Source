/*  Battle Text Parser
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <limits>
#include <mutex>
#include <numeric>
#include <set>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Strings/StringTools.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonTools/OCR/OCR_StringNormalization.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

using NameType = BattleEventName::Type;

constexpr double IMPOSSIBLE = std::numeric_limits<double>::infinity();


const EnumStringMap<BattleEventType>& EVENT_TYPES(){
    static const EnumStringMap<BattleEventType> database{
        {BattleEventType::OTHER,                    "other"},
        {BattleEventType::MOVE_USED,                "move-used"},
        {BattleEventType::FAINTED,                  "fainted"},
        {BattleEventType::SENT_OUT,                 "sent-out"},
        {BattleEventType::WITHDREW,                 "withdrew"},
        {BattleEventType::DRAGGED_OUT,              "dragged-out"},
        {BattleEventType::MEGA_EVOLUTION_STARTED,   "mega-evolution-started"},
        {BattleEventType::MEGA_EVOLVED,             "mega-evolved"},
        {BattleEventType::FLINCHED,                 "flinched"},
        {BattleEventType::STATUS_INFLICTED,         "status-inflicted"},
        {BattleEventType::STATUS_CURED,             "status-cured"},
        {BattleEventType::CANT_MOVE,                "cant-move"},
        {BattleEventType::CONDITION_STARTED,        "condition-started"},
        {BattleEventType::CONDITION_ACTIVE,         "condition-active"},
        {BattleEventType::CONDITION_ENDED,          "condition-ended"},
        {BattleEventType::NO_EFFECT,                "no-effect"},
        {BattleEventType::DAMAGED,                  "damaged"},
        {BattleEventType::HEALED,                   "healed"},
        {BattleEventType::WEATHER_STARTED,          "weather-started"},
        {BattleEventType::WEATHER_ENDED,            "weather-ended"},
        {BattleEventType::WEATHER_SUPPRESSED,       "weather-suppressed"},
        {BattleEventType::TERRAIN_STARTED,          "terrain-started"},
        {BattleEventType::TERRAIN_ENDED,            "terrain-ended"},
        {BattleEventType::FIELD_STARTED,            "field-started"},
        {BattleEventType::FIELD_ENDED,              "field-ended"},
        {BattleEventType::SIDE_STARTED,             "side-started"},
        {BattleEventType::SIDE_ENDED,               "side-ended"},
        {BattleEventType::SIDES_SWAPPED,            "sides-swapped"},
        {BattleEventType::BLOWN_AWAY,               "blown-away"},
        {BattleEventType::POSITIONS_SWAPPED,        "positions-swapped"},
        {BattleEventType::STAT_CHANGED,             "stat-changed"},
        {BattleEventType::STAT_LIMIT,               "stat-limit"},
        {BattleEventType::STATS_RESET,              "stats-reset"},
        {BattleEventType::STATS_INVERTED,           "stats-inverted"},
        {BattleEventType::STATS_SWAPPED,            "stats-swapped"},
        {BattleEventType::STATS_COPIED,             "stats-copied"},
        {BattleEventType::EFFECTIVENESS,            "effectiveness"},
        {BattleEventType::CRITICAL_HIT,             "critical-hit"},
        {BattleEventType::ONE_HIT_KO,               "one-hit-ko"},
        {BattleEventType::HIT_COUNT,                "hit-count"},
        {BattleEventType::MISSED,                   "missed"},
        {BattleEventType::MOVE_FAILED,              "move-failed"},
        {BattleEventType::PROTECTED,                "protected"},
        {BattleEventType::ENDURED,                  "endured"},
        {BattleEventType::ITEM_USED,                "item-used"},
        {BattleEventType::ITEM_REVEALED,            "item-revealed"},
        {BattleEventType::ITEM_LOST,                "item-lost"},
        {BattleEventType::ITEM_GAINED,              "item-gained"},
        {BattleEventType::ITEMS_SWAPPED,            "items-swapped"},
        {BattleEventType::ABILITY_REVEALED,         "ability-revealed"},
        {BattleEventType::FORM_CHANGED,             "form-changed"},
        {BattleEventType::TRANSFORMED,              "transformed"},
        {BattleEventType::REVIVED,                  "revived"},
        {BattleEventType::TYPE_CHANGED,             "type-changed"},
        {BattleEventType::BATTLE_ENDED,             "battle-ended"},
    };
    return database;
}

const EnumStringMap<NameType>& NAME_TYPES(){
    static const EnumStringMap<NameType> database{
        {NameType::POKEMON, "pokemon"},
        {NameType::MEGA,    "mega"},
        {NameType::MOVE,    "move"},
        {NameType::ITEM,    "item"},
        {NameType::ABILITY, "ability"},
        {NameType::TYPE,    "type"},
        {NameType::STAT,    "stat"},
        {NameType::TRAINER, "trainer"},
        {NameType::TITLE,   "title"},
        {NameType::NUMBER,  "number"},
    };
    return database;
}


//  Meaning of a message. It is the same in every language.
struct Message{
    std::string label;
    BattleEventType type;
    std::string value;
    BattleSide side;
    std::set<size_t> opponent_slots;
    std::set<size_t> unknown_slots;     //  The text doesn't tell the side of these Pokemon.
};

const JsonObject& messages_json(){
    static const JsonValue json = load_json_file(RESOURCE_PATH() + "PokemonChampions/BattleMessages.json");
    return json.to_object_throw();
}

void read_slots(std::set<size_t>& slots, const JsonObject& json, const char* key){
    if (const JsonArray* array = json.get_array(key)){
        for (const JsonValue& slot : *array){
            slots.insert((size_t)slot.to_integer_throw());
        }
    }
}

const std::map<std::string, Message>& MESSAGES(){
    static const std::map<std::string, Message> database = []{
        std::map<std::string, Message> ret;
        for (const auto& item : messages_json().get_object_throw("Messages")){
            const JsonObject& json = item.second.to_object_throw();
            Message message;
            message.label = item.first;
            message.type = EVENT_TYPES().get_enum(json.get_string_throw("event"));
            message.value = json.get_string_default("value");
            const std::string side = json.get_string_default("side");
            message.side = side == "own" ? BattleSide::OWN
                : side == "opponent" ? BattleSide::OPPONENT
                : BattleSide::NONE;
            read_slots(message.opponent_slots, json, "opponent");
            read_slots(message.unknown_slots, json, "unknown");
            ret.emplace(item.first, std::move(message));
        }
        return ret;
    }();
    return database;
}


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
Names load_names(const std::string& filename, const std::string& language){
    const JsonValue json = load_json_file(RESOURCE_PATH() + filename);
    return load_names(json.to_object_throw().get_object_throw(language));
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


//  A letter, a word that depends on the grammar, or a name.
struct TemplatePart{
    //  One of these. A letter only has one.
    std::vector<std::u32string> words;

    //  For a name. `words` is empty.
    NameType name_type = NameType::POKEMON;
    size_t name_index = 0;
};

struct Template{
    const Message* message;
    std::vector<TemplatePart> parts;
    size_t letters = 0;     //  Without the names and the words that depend on the grammar.
};

//  `text`: e.g. "{pokemon:0} harvested {~a|an}{item:1}!"
Template make_template(const Message& message, const std::string& text){
    Template ret{&message, {}};
    size_t position = 0;
    while (true){
        const size_t start = std::min(text.find('{', position), text.size());
        for (char32_t letter : OCR::normalize_utf32(text.substr(position, start - position))){
            ret.parts.emplace_back(TemplatePart{{std::u32string(1, letter)}});
            ret.letters++;
        }
        if (start == text.size()){
            return ret;
        }

        const size_t end = text.find('}', start);
        const std::string tag = end == std::string::npos ? "" : text.substr(start + 1, end - start - 1);
        const size_t colon = tag.find(':');
        TemplatePart part;
        if (tag.starts_with('~')){
            for (const std::string& word : StringTools::split(tag.substr(1), "|")){
                part.words.emplace_back(OCR::normalize_utf32(word));
            }
        }else if (colon != std::string::npos){
            part.name_type = NAME_TYPES().get_enum(tag.substr(0, colon));
            part.name_index = std::stoul(tag.substr(colon + 1));
        }else{
            throw ParseException("Invalid battle message: " + text);
        }
        ret.parts.emplace_back(std::move(part));
        position = end + 1;
    }
}

//  When a Pokemon with a title is sent out, the game writes the title before or after its name, e.g.
//  "Go! Pikachu the Rank Master!". Returns the message with and without a title for each Pokemon.
std::vector<std::string> add_titles(const std::string& text){
    std::vector<std::string> ret{text};
    for (const char* name : {"{pokemon:0}", "{pokemon:1}", "{pokemon:2}"}){
        const size_t size = ret.size();
        for (size_t c = 0; c < size; c++){
            const size_t start = ret[c].find(name);
            if (start != std::string::npos){
                ret.emplace_back(std::string(ret[c]).insert(start, "{title:0}"));
                ret.emplace_back(std::string(ret[c]).insert(ret[c].find('}', start) + 1, "{title:0}"));
            }
        }
    }
    return ret;
}

}


struct BattleTextParser::LanguageTexts{
    std::vector<Template> templates;
    std::map<NameType, Names> names;
    std::map<FieldEffect::Type, Names> field_effects;
};


namespace{


const JsonObject& field_effects_json(){
    static const JsonValue json = load_json_file(RESOURCE_PATH() + "PokemonChampions/BattleFieldEffects.json");
    return json.to_object_throw();
}


}


const std::string& battle_event_type_slug(BattleEventType type){
    return EVENT_TYPES().get_string(type);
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


const BattleEventName* BattleEvent::name(BattleEventName::Type name_type, size_t index) const{
    for (const BattleEventName& item : names){
        if (item.type != name_type){
            continue;
        }
        if (index == 0){
            return &item;
        }
        index--;
    }
    return nullptr;
}

std::string BattleEvent::to_str() const{
    std::string ret = battle_event_type_slug(type);
    if (type == BattleEventType::OTHER){
        ret += " (" + label + ")";
    }
    if (!value.empty()){
        ret += " " + value;
    }
    if (side != BattleSide::NONE){
        ret += side == BattleSide::OWN ? " (own side)" : " (opponent's side)";
    }
    bool first = true;
    for (const BattleEventName& item : names){
        ret += first ? ": " : ", ";
        first = false;
        if (item.side != BattleSide::NONE){
            ret += item.side == BattleSide::OWN ? "own " : "opponent ";
        }
        ret += item.slug.empty() ? "\"" + item.text + "\"" : item.slug;
    }
    return ret;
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
    const JsonObject& templates = messages_json().get_object_throw("Templates").get_object_throw(code);

    auto ret = std::make_unique<LanguageTexts>();
    for (const auto& item : MESSAGES()){
        for (const JsonValue& text : templates.get_array_throw(item.first)){
            const std::string& str = text.to_string_throw();
            const bool sent_out = item.second.type == BattleEventType::SENT_OUT;
            for (const std::string& version : sent_out ? add_titles(str) : std::vector<std::string>{str}){
                ret->templates.emplace_back(make_template(item.second, version));
            }
        }
    }
    ret->names.emplace(NameType::MEGA,      load_names("PokemonChampions/BattleMegas.json", code));
    ret->names.emplace(NameType::MOVE,      load_names("PokemonChampions/BattleMoves.json", code));
    ret->names.emplace(NameType::ITEM,      load_names("PokemonChampions/BattleItems.json", code));
    ret->names.emplace(NameType::ABILITY,   load_names("PokemonChampions/BattleAbilities.json", code));
    ret->names.emplace(NameType::TYPE,      load_names("PokemonChampions/BattleTypes.json", code));
    ret->names.emplace(NameType::STAT,      load_names("PokemonChampions/BattleStats.json", code));

    for (const auto& item : FIELD_EFFECT_TYPE_SLUGS()){
        const JsonObject& effects = field_effects_json().get_object_throw(item.second);
        ret->field_effects.emplace(item.first, load_names(effects.get_object_throw(code)));
    }

    const JsonValue species = load_json_file(RESOURCE_PATH() + "Pokemon/PokemonNameOCR/PokemonOCR-" + code + ".json");
    ret->names.emplace(NameType::POKEMON,   load_names(species.to_object_throw()));

    const JsonValue titles = load_json_file(RESOURCE_PATH() + "PokemonChampions/BattleTitles.json");
    for (const JsonValue& title : titles.to_object_throw().get_array_throw(code)){
        ret->names[NameType::TITLE].emplace(OCR::normalize_utf32(title.to_string_throw()), "");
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
