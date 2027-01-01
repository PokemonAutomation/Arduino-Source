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
#include "Common/Cpp/Strings/Unicode.h"
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonTools/OCR/OCR_StringNormalization.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

using NameType = BattleEventName::Type;

//  The error of a match is a sum of these, one per letter. A wrong, missing or extra letter is 1.
constexpr double TRAINER_LETTER_COST = 0.30;    //  A letter of a Trainer's name, which can be anything.

//  Added for each letter of any name. If two messages fit, this picks the one that explains more.
constexpr double NAME_LETTER_COST = 0.001;

//  The most characters in the name of a Trainer.
constexpr size_t MAX_TRAINER_NAME_LENGTH = 12;
constexpr size_t MAX_NUMBER_LENGTH = 3;

//  With this many letters or less next to the name of a Trainer, almost any short text looks like the
//  message. All of these messages have an exclamation mark.
constexpr size_t SHORT_MESSAGE_LETTERS = 4;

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

    BattleSide pokemon_side(size_t slot) const{
        return unknown_slots.contains(slot) ? BattleSide::NONE
            : opponent_slots.contains(slot) ? BattleSide::OPPONENT
            : BattleSide::OWN;
    }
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


const JsonObject& popups_json(){
    static const JsonValue json = load_json_file(RESOURCE_PATH() + "PokemonChampions/BattlePopups.json");
    return json.to_object_throw();
}

//  By their key in the JSON file.
const std::map<std::string, Message>& POPUPS(){
    static const std::map<std::string, Message> database{
        {"ability", {"msg_ui_btl_tokusei",  BattleEventType::ABILITY_REVEALED,  "", BattleSide::NONE, {}, {}}},
        {"item",    {"msg_ui_btl_item",     BattleEventType::ITEM_USED,         "", BattleSide::NONE, {}, {}}},
    };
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
                const double cost = (double)distances[length] + (double)length * NAME_LETTER_COST;
                NameMatch& best = ret[start][start + length];
                if (distances[length] <= max_distance && cost < best.cost){
                    best = NameMatch{cost, &slug};
                }
            }
        }
    }
    return ret;
}

//  A name that can be anything.
NameMatches match_any_name(size_t text_length, size_t max_length, double letter_cost){
    NameMatches ret(text_length + 1, std::vector<NameMatch>(text_length + 1));
    for (size_t start = 0; start < text_length; start++){
        for (size_t end = start + 1; end <= std::min(text_length, start + max_length); end++){
            ret[start][end].cost = (double)(end - start) * (letter_cost + NAME_LETTER_COST);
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


//  The text to read, normalized for comparing. It keeps where each letter comes from.
struct InputText{
    std::u32string original;
    std::u32string normalized;
    std::vector<size_t> origins;    //  Index in `original` of each letter of `normalized`.

    //  More than 1 for Korean, where a character is split into its letters.
    size_t max_letters_per_character = 1;

    explicit InputText(const std::string& text)
        : original(utf8_to_utf32(text))
    {
        std::replace(original.begin(), original.end(), U'\n', U' ');
        for (size_t c = 0; c < original.size(); c++){
            const std::u32string letters = OCR::normalize_utf32(utf32_to_str(std::u32string(1, original[c])));
            max_letters_per_character = std::max(max_letters_per_character, letters.size());
            for (char32_t ch : letters){
                normalized += ch;
                origins.emplace_back(c);
            }
        }
    }

    bool has_exclamation_mark() const{
        return original.find_first_of(U"!\uff01") != std::u32string::npos;
    }
    std::string original_text(size_t start, size_t end) const{
        return utf32_to_str(original.substr(origins[start], origins[end - 1] - origins[start] + 1));
    }
};


}


struct BattleTextParser::LanguageTexts{
    std::vector<Template> templates;
    std::vector<Template> popups;
    std::map<NameType, Names> names;
    std::map<FieldEffect::Type, Names> field_effects;
};


namespace{


//  Find the template that needs the fewest changes to become the text.
class Matcher{
public:
    Matcher(const std::map<NameType, Names>& names, const std::string& text)
        : m_names(names)
        , m_input(text)
        , m_size(m_input.normalized.size())
        , m_max_cost(MAX_BATTLE_TEXT_ERROR * (double)m_size)
    {}

    //  Try the template, and keep it if it is the best one so far.
    //  `need_fixed_text`: some of the text that isn't a name must be there too.
    void match(const Template& item, bool need_fixed_text = true){
        //  This is the Levenshtein distance, but a name is matched as a whole.
        //  cells[i] is the best way to match the parts so far with the first i letters of the text.
        std::vector<FoundName> names;
        std::vector<Cell> cells(m_size + 1);
        for (size_t i = 0; i <= m_size; i++){
            cells[i].cost = (double)i;
        }
        std::vector<Cell> previous;
        for (const TemplatePart& part : item.parts){
            previous.swap(cells);
            cells.assign(m_size + 1, Cell());
            if (part.words.empty()){
                match_name(part, previous, cells, names);
            }else{
                match_words(part, previous, cells);
            }
            //  Letters in the text that aren't in the message.
            for (size_t i = 1; i <= m_size; i++){
                cells[i].use_if_better(cells[i - 1], 1);
            }
            //  The costs can only go up.
            if (std::none_of(cells.begin(), cells.end(), [&](const Cell& cell){ return can_be_best(cell.cost); })){
                return;
            }
        }

        const double cost = cells[m_size].cost;
        if (!can_be_best(cost)){
            return;
        }

        std::vector<FoundName> found;
        double fixed_cost = cost;
        bool any_known_name = false;
        for (size_t c = cells[m_size].last_name; c != NO_NAME; c = names[c].previous){
            found.emplace_back(names[c]);
            fixed_cost -= names[c].match.cost;
            any_known_name |= names[c].match.slug != nullptr;
        }
        if (need_fixed_text){
            //  A name alone isn't a message, even if the rest of "Go! Garchomp!" is short.
            if (fixed_cost * 2 > (double)item.letters + 0.001){
                return;
            }
            if (!found.empty() && !any_known_name &&
                item.letters <= SHORT_MESSAGE_LETTERS && !m_input.has_exclamation_mark()
            ){
                return;
            }
        }
        m_best_cost = cost;
        m_best = &item;
        m_best_names = std::move(found);
    }

    std::optional<BattleEvent> result() const{
        if (m_best == nullptr){
            return std::nullopt;
        }
        const Message& message = *m_best->message;
        BattleEvent event;
        event.type = message.type;
        event.value = message.value;
        event.side = message.side;
        event.label = message.label;
        event.text = utf32_to_str(m_input.original);
        event.error = m_best_cost / (double)m_size;

        //  A name that is twice in the message only counts once.
        std::map<size_t, BattleEventName> names;
        for (const FoundName& found : m_best_names){
            const NameType type = found.part->name_type;
            if (type == NameType::TRAINER || type == NameType::TITLE){
                continue;
            }
            BattleEventName& name = names[found.part->name_index];
            name.type = type;
            name.text = m_input.original_text(found.start, found.end);
            name.slug = found.match.slug == nullptr ? "" : *found.match.slug;
            if (type == NameType::POKEMON){
                name.side = message.pokemon_side(found.part->name_index);
            }
        }
        for (auto& item : names){
            event.names.emplace_back(std::move(item.second));
        }
        return event;
    }

private:
    static constexpr size_t NO_NAME = (size_t)0 - 1;

    struct FoundName{
        const TemplatePart* part;
        size_t start;
        size_t end;
        NameMatch match;
        size_t previous;    //  Index of the name before this one, or NO_NAME.
    };

    struct Cell{
        double cost = IMPOSSIBLE;
        size_t last_name = NO_NAME;

        void use_if_better(const Cell& from, double added_cost){
            if (from.cost + added_cost < cost){
                cost = from.cost + added_cost;
                last_name = from.last_name;
            }
        }
    };

    bool can_be_best(double cost) const{
        return cost < m_best_cost && cost <= m_max_cost;
    }

    void match_words(const TemplatePart& part, const std::vector<Cell>& previous, std::vector<Cell>& cells) const{
        for (size_t i = 0; i <= m_size; i++){
            for (const std::u32string& word : part.words){
                if (word.size() <= i && m_input.normalized.compare(i - word.size(), word.size(), word) == 0){
                    cells[i].use_if_better(previous[i - word.size()], 0);
                }
            }
            cells[i].use_if_better(previous[i], 1);             //  It is missing.
            if (i > 0){
                cells[i].use_if_better(previous[i - 1], 1);     //  It is another letter.
            }
        }
    }

    void match_name(
        const TemplatePart& part, const std::vector<Cell>& previous, std::vector<Cell>& cells,
        std::vector<FoundName>& names
    ){
        const NameMatches& matches = name_matches(part.name_type);
        for (size_t end = 1; end <= m_size; end++){
            size_t best_start = 0;
            for (size_t start = 0; start < end; start++){
                const double cost = previous[start].cost + matches[start][end].cost;
                if (cost < cells[end].cost){
                    cells[end].cost = cost;
                    best_start = start;
                }
            }
            if (cells[end].cost < IMPOSSIBLE){
                cells[end].last_name = names.size();
                names.emplace_back(FoundName{
                    &part, best_start, end, matches[best_start][end], previous[best_start].last_name
                });
            }
        }
    }

    const NameMatches& name_matches(NameType type){
        auto iter = m_name_matches.find(type);
        if (iter == m_name_matches.end()){
            NameMatches matches =
                type == NameType::TRAINER ? match_any_name(
                    m_size, MAX_TRAINER_NAME_LENGTH * m_input.max_letters_per_character, TRAINER_LETTER_COST
                ) :
                type == NameType::NUMBER ? match_any_name(m_size, MAX_NUMBER_LENGTH, 0) :
                match_names(m_names.at(type), m_input.normalized);
            iter = m_name_matches.emplace(type, std::move(matches)).first;
        }
        return iter->second;
    }

private:
    const std::map<NameType, Names>& m_names;
    const InputText m_input;
    const size_t m_size;
    const double m_max_cost;
    std::map<NameType, NameMatches> m_name_matches;

    double m_best_cost = IMPOSSIBLE;
    const Template* m_best = nullptr;
    std::vector<FoundName> m_best_names;
};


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
    for (const auto& item : POPUPS()){
        const JsonObject& popups = popups_json().get_object_throw(item.first);
        for (const JsonValue& text : popups.get_array_throw(code)){
            ret->popups.emplace_back(make_template(item.second, text.to_string_throw()));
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

std::optional<BattleEvent> BattleTextParser::parse(Language language, const std::string& text) const{
    const LanguageTexts& data = texts(language);
    Matcher matcher(data.names, text);
    for (const Template& item : data.templates){
        matcher.match(item);
    }
    return matcher.result();
}

std::optional<BattleEvent> BattleTextParser::parse_popup(
    Language language,
    const std::string& line0, const std::string& line1,
    BattleSide side
) const{
    //  There is a name on each line. If one is missing, a part of the other one could look like both.
    if (OCR::normalize_utf32(line0).empty() || OCR::normalize_utf32(line1).empty()){
        return std::nullopt;
    }

    const LanguageTexts& data = texts(language);
    Matcher matcher(data.names, line0 + "\n" + line1);
    for (const Template& item : data.popups){
        //  Only a letter or two of a popup aren't names. So it is fine if they are all misread.
        matcher.match(item, false);
    }
    std::optional<BattleEvent> ret = matcher.result();
    if (!ret){
        return std::nullopt;
    }
    for (BattleEventName& name : ret->names){
        if (name.type == NameType::POKEMON){
            name.side = side;
        }
    }
    return ret;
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



//  Write every message of the game with some names in it, and check that it reads back the same.
class Test_BattleTextParser_AllMessages : public UnitTest{
public:
    Test_BattleTextParser_AllMessages(Language language)
        : UnitTest("PokemonChampions::BattleTextParser - All messages: " + language_data(language).name)
        , m_language(language)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string& code = language_data(m_language).code;
        const JsonObject& templates = messages_json().get_object_throw("Templates").get_object_throw(code);

        const Samples samples = make_samples();
        size_t failures = 0;
        std::string first_failure;
        for (const auto& item : MESSAGES()){
            scope.throw_if_cancelled();
            for (const JsonValue& text : templates.get_array_throw(item.first)){
                std::string error = check(item.second, text.to_string_throw(), samples);
                if (error.empty()){
                    continue;
                }
                logger.log(error, COLOR_RED);
                if (failures++ == 0){
                    first_failure = std::move(error);
                }
            }
        }
        if (failures > 0){
            return std::to_string(failures) + " messages failed. " + first_failure;
        }
        return true;
    }

private:
    //  Some names of each type: the slug, and the name in this language.
    using Samples = std::map<NameType, std::vector<std::pair<std::string, std::string>>>;

    Samples make_samples() const{
        const std::string& code = language_data(m_language).code;
        Samples ret;
        auto add = [&](NameType type, const std::string& file, std::initializer_list<const char*> slugs){
            const JsonValue json = load_json_file(RESOURCE_PATH() + "PokemonChampions/" + file);
            const JsonObject& names = json.to_object_throw().get_object_throw(code);
            for (const char* slug : slugs){
                ret[type].emplace_back(slug, names.get_array_throw(slug)[0].to_string_throw());
            }
        };
        add(NameType::MEGA,     "BattleMegas.json",     {"charizard-mega-x"});
        add(NameType::MOVE,     "BattleMoves.json",     {"earthquake", "vine-whip", "flare-blitz"});
        add(NameType::ITEM,     "BattleItems.json",     {"leftovers", "sitrus-berry", "focus-sash", "choice-scarf"});
        add(NameType::ABILITY,  "BattleAbilities.json", {"rough-skin", "intimidate"});
        add(NameType::TYPE,     "BattleTypes.json",     {"water"});
        add(NameType::STAT,     "BattleStats.json",     {"attack", "defense", "sp-atk", "sp-def", "speed"});
        for (const char* slug : {"garchomp", "venusaur", "incineroar"}){
            ret[NameType::POKEMON].emplace_back(slug, Pokemon::get_pokemon_name(slug).display_name(m_language));
        }
        ret[NameType::TRAINER].emplace_back("", "Zyx");
        ret[NameType::NUMBER].emplace_back("", "3");
        return ret;
    }

    std::string check(const Message& message, const std::string& text, const Samples& samples) const{
        std::string rendered;
        std::map<size_t, std::string> expected;
        size_t position = 0;
        while (position < text.size()){
            const size_t start = text.find('{', position);
            rendered += text.substr(position, start == std::string::npos ? start : start - position);
            if (start == std::string::npos){
                break;
            }
            const size_t end = text.find('}', start);
            if (text[start + 1] == '~'){
                rendered += text.substr(start + 2, std::min(text.find('|', start), end) - start - 2);
            }else{
                const size_t colon = text.find(':', start);
                const size_t index = std::stoul(text.substr(colon + 1));
                const NameType type = NAME_TYPES().get_enum(text.substr(start + 1, colon - start - 1));
                const auto& names = samples.at(type);
                const auto& [slug, name] = names[index % names.size()];
                rendered += name;
                if (type != NameType::TRAINER){
                    expected[index] = slug.empty() ? name : slug;
                }
            }
            position = end + 1;
        }

        const std::optional<BattleEvent> event = BattleTextParser::instance().parse(m_language, rendered);
        const std::string prefix = message.label + ": \"" + rendered + "\" read as ";
        if (!event){
            return prefix + "nothing";
        }
        bool ok = event->type == message.type && event->value == message.value && event->side == message.side;
        ok &= event->names.size() == expected.size();
        auto name = event->names.begin();
        for (const auto& item : expected){
            if (!ok){
                break;
            }
            ok &= (name->slug.empty() ? name->text : name->slug) == item.second;
            if (name->type == NameType::POKEMON){
                ok &= name->side == message.pokemon_side(item.first);
            }
            ++name;
        }
        return ok ? "" : prefix + event->label + " = " + event->to_str();
    }

    const Language m_language;
};


//  Text with titles and OCR errors.
class Test_BattleTextParser_Text : public UnitTest{
public:
    Test_BattleTextParser_Text(Language language, const std::string& text, std::string expected)
        : UnitTest("PokemonChampions::BattleTextParser - " + language_data(language).name + ": " + text)
        , m_language(language)
        , m_text(text)
        , m_expected(std::move(expected))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const std::optional<BattleEvent> event = BattleTextParser::instance().parse(m_language, m_text);
        const std::string received = event ? event->to_str() : "";
        if (received != m_expected){
            return "Expected \"" + m_expected + "\", received \"" + received + "\"";
        }
        return true;
    }

private:
    const Language m_language;
    const std::string m_text;
    const std::string m_expected;
};


class Test_BattleTextParser_Popup : public UnitTest{
public:
    Test_BattleTextParser_Popup(
        Language language, const std::string& line0, const std::string& line1,
        BattleSide side, std::string expected
    )
        : UnitTest("PokemonChampions::BattleTextParser - Popup: " + language_data(language).name + ": " + line0 + " " + line1)
        , m_language(language)
        , m_line0(line0)
        , m_line1(line1)
        , m_side(side)
        , m_expected(std::move(expected))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const std::optional<BattleEvent> event = BattleTextParser::instance().parse_popup(
            m_language, m_line0, m_line1, m_side
        );
        const std::string received = event ? event->to_str() : "";
        if (received != m_expected){
            return "Expected \"" + m_expected + "\", received \"" + received + "\"";
        }
        return true;
    }

private:
    const Language m_language;
    const std::string m_line0;
    const std::string m_line1;
    const BattleSide m_side;
    const std::string m_expected;
};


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
        database.add<Test_BattleTextParser_AllMessages>(language);
        database.add<Test_BattleTextParser_FieldEffects>(language);
    }

    auto add = [&](Language language, const std::string& text, std::string expected){
        database.add<Test_BattleTextParser_Text>(language, text, std::move(expected));
    };
    add(Language::English, "The opposing Garchomp used\nEarthquake!", "move-used: opponent garchomp, earthquake");
    add(Language::English, "The opposlng Garchornp usedEarthquoke!", "move-used: opponent garchomp, earthquake");
    add(Language::English, "The opposing Incineroar fainted!", "fainted: opponent incineroar");
    add(Language::English, "Go! Farigiraf and\nPrimarina!", "sent-out: own farigiraf, own primarina");
    add(Language::English, "The Trainer sent out Rillaboom!", "sent-out: opponent rillaboom");
    add(Language::English, "The Trainer withdrewSalamence!", "withdrew: opponent salamence");
    add(Language::English, "The opposing Golisopod went back to the Trainer!", "withdrew: opponent golisopod");
    add(Language::English, "You defeated the Trainer!", "battle-ended win");
    add(Language::English, "You lost to the Trainer!", "battle-ended loss");
    add(Language::English, "Zyx lost!", "battle-ended win");
    add(Language::English, "Zyx won!", "battle-ended loss");
    //  Any other name is fine too.
    add(Language::English, "L sent out Golisopod!", "sent-out: opponent golisopod");
    add(Language::English, "The opposing Golisopod’s Golisopite is reacting to Zyx’s Omni Ring!",
        "mega-evolution-started: opponent golisopod, golisopite, omni-ring");
    add(Language::English, "The Trainer sent out Vanilluxe the Sleepy!", "sent-out: opponent vanilluxe");
    add(Language::English, "Go Garchomp", "sent-out: own garchomp");
    add(Language::English, "Go! Pikachu the Dozy and\nIncineroar the Rnk Master!", "sent-out: own pikachu, own incineroar");
    add(Language::German, "Los, Kampfveteran Tauboss!", "sent-out: own pidgeot");
    add(Language::Japanese, "ゆけっ！\nべテランの　ガブリアス！", "sent-out: own garchomp");
    add(Language::English, "The opposing Incineroar is ready to help Farigiraf!",
        "other (BTL_STRID_SET_Tedasuke_E): opponent incineroar, opponent farigiraf");
    add(Language::English, "Furfrou frisked Garchomp and found its Sitrus Berry!",
        "item-revealed: own furfrou, opponent garchomp, sitrus-berry");
    add(Language::English, "Garchomp was frisked, revealing its Sitrus Berry!", "item-revealed: garchomp, sitrus-berry");
    add(Language::English, "The opposing player’s time has run out! The battle is over!", "battle-ended win");
    add(Language::English, "It started to rain!", "weather-started rain");
    add(Language::English, "The opposing Charizard has Mega Evolved into\nMega Charizard Y!",
        "mega-evolved: opponent charizard, charizard-mega-y");
    add(Language::English, "A tailwind started blowing on the opposing side!", "side-started tailwind (opponent's side)");
    add(Language::French, "Le Carchacrok ennemi utilise Séisme !", "move-used: opponent garchomp, earthquake");
    add(Language::French, "L’Archéduc ennemi est K.O. !", "fainted: opponent decidueye");
    add(Language::Japanese, "相手の　ガブリアスの\nじしん！", "move-used: opponent garchomp, earthquake");
    add(Language::Japanese, "フシギバナの\nつるのムチ！", "move-used: own venusaur, vine-whip");

    //  Not battle messages.
    add(Language::English, "Archaludon", "");
    add(Language::English, "The opposing Garchomp", "");
    add(Language::Japanese, "ガブリアス", "");
    add(Language::English, "", "");
    //  Nicknames.
    add(Language::English, "The opposing Rex used Fake Out!", "");
    add(Language::English, "Go! Rex!", "");
    add(Language::English, "Select 4 Pokémon to send into battle.", "");
    add(Language::English, "Communicating... Please stand by.", "");
    //  Something bright behind the text box, and the clock.
    add(Language::English, "The Trainerent ut Polteageist he Sle!", "");
    add(Language::English, "The opposing Gc'isonog ad", "");
    add(Language::English, "goe ", "");
    add(Language::English, "lost", "");
    add(Language::English, "won", "");
    //  The win streak before the battle. The text box only has the top of it.
    add(Language::English, ", Win St", "");
    add(Language::English, ", 2-Win St", "");
    add(Language::English, ",  5Win Ste", "");
    add(Language::English, "2-Win Streak!", "");
    add(Language::English, "g\n05:56", "");

    auto add_popup = [&](
        Language language, const std::string& line0, const std::string& line1,
        BattleSide side, std::string expected
    ){
        database.add<Test_BattleTextParser_Popup>(language, line0, line1, side, std::move(expected));
    };
    const BattleSide OWN = BattleSide::OWN;
    const BattleSide OPPONENT = BattleSide::OPPONENT;
    add_popup(Language::English, "Garchomp’s", "Rough Skin", OPPONENT, "ability-revealed: opponent garchomp, rough-skin");
    add_popup(Language::English, "Garchornp", "Rouqh Skin", OWN, "ability-revealed: own garchomp, rough-skin");
    add_popup(Language::English, "Incineroar’s", "Sitrus Berry", OWN, "item-used: own incineroar, sitrus-berry");
    add_popup(Language::Japanese, "ガブリアスの", "さめはだ", OWN, "ability-revealed: own garchomp, rough-skin");
    add_popup(Language::Spanish, "Intimidación", "de Incineroar", OPPONENT, "ability-revealed: opponent incineroar, intimidate");
    add_popup(Language::French, "Intimidation", "d’Archéduc", OWN, "ability-revealed: own decidueye, intimidate");
    add_popup(Language::French, "Baie Sitrus", "de Carchacrok", OWN, "item-used: own garchomp, sitrus-berry");
    add_popup(Language::German, "Rauhaut", "von Knakrack", OWN, "ability-revealed: own garchomp, rough-skin");
    add_popup(Language::Italian, "Garchomp usa", "Baccacedro", OPPONENT, "item-used: opponent garchomp, sitrus-berry");
    add_popup(Language::Korean, "한카리아스의", "까칠한피부", OWN, "ability-revealed: own garchomp, rough-skin");
    add_popup(Language::ChineseSimplified, "烈咬陆鲨的", "粗糙皮肤", OWN, "ability-revealed: own garchomp, rough-skin");
    add_popup(Language::ChineseTraditional, "烈咬陸鯊使用了", "文柚果！", OWN, "item-used: own garchomp, sitrus-berry");
    add_popup(Language::English, "Garchomp’s", "Zzzzzzzz", OWN, "");
    add_popup(Language::English, "", "Neutralizing Gas", OWN, "");
    add_popup(Language::English, "Select Pokémon", "Communicating...", OWN, "");
}



}
}
}
