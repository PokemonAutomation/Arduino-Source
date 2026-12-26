/*  Battle Text Parser
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <limits>
#include <mutex>
#include <set>
#include <string_view>
#include <unordered_map>
#include "Common/Cpp/EnumStringMap.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Strings/Unicode.h"
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonTools/OCR/OCR_StringNormalization.h"
#include "CommonTools/OCR/OCR_TextMatcher.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "PokemonChampions_BattleTextParser.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

using NameType = BattleEventName::Type;

//  The error of a match is a sum of these, one per letter. A wrong, missing or extra letter is 1.
constexpr double FREE_NAME_COST = 0.30;     //  A letter of a nickname or of a Trainer's name.
constexpr double UNKNOWN_NAME_COST = 0.60;  //  A letter of a name that should be known but isn't.

//  Added for each letter of any name. If two messages fit, this picks the one that explains more.
constexpr double NAME_LETTER_COST = 0.001;

//  The most characters in the nickname of a Pokemon or in the name of a player.
constexpr size_t MAX_FREE_NAME_LENGTH = 12;

//  To find where a name starts and ends, try every place where the text around it needs at most
//  this much more than at the best place.
constexpr double SPLIT_SLACK = 1.0;

//  With this many letters or less that aren't names, like "Go! Garchomp!", almost any short text looks
//  like the message with a nickname in it. All of these messages have an exclamation mark.
constexpr size_t SHORT_MESSAGE_LETTERS = 3;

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


//  The names of one type in one language.
class NameDictionary{
public:
    NameDictionary() = default;
    explicit NameDictionary(const JsonObject& json){
        for (const auto& item : json){
            for (const JsonValue& name : item.second.to_array_throw()){
                std::u32string normalized = OCR::normalize_utf32(name.to_string_throw());
                if (!normalized.empty()){
                    m_max_length = std::max(m_max_length, normalized.size());
                    m_names.emplace(std::move(normalized), item.first);
                }
            }
        }
    }

    //  Slug of this exact name, or nullptr if there is none.
    const std::string* find(const std::u32string& text) const{
        auto iter = m_names.find(text);
        return iter == m_names.end() ? nullptr : &iter->second;
    }

    //  Find the closest name. Returns the number of wrong letters, or `IMPOSSIBLE` if no name is
    //  close enough. This is slow.
    double find_closest(const std::u32string& text, std::string& slug) const{
        size_t best = std::max<size_t>(text.size() / 4, 1) + 1;
        if (text.size() < 3){
            return IMPOSSIBLE;
        }
        double ret = IMPOSSIBLE;
        for (const auto& item : m_names){
            const size_t length = item.first.size();
            if (std::max(length, text.size()) - std::min(length, text.size()) >= best){
                continue;
            }
            const size_t distance = OCR::levenshtein_distance(item.first, text);
            if (distance < best){
                best = distance;
                ret = (double)distance;
                slug = item.second;
            }
        }
        return ret;
    }

    size_t max_length() const{ return m_max_length; }

private:
    std::map<std::u32string, std::string> m_names;
    size_t m_max_length = 0;
};


//  A part of a message without names: letters that are always the same, and words that depend on
//  the grammar, like "a" or "an".
struct FixedLetter{
    char32_t letter;
    std::vector<std::u32string> words;  //  If not empty, it is one of these, and `letter` is unused.
};
using FixedText = std::vector<FixedLetter>;

struct Slot{
    NameType type;
    size_t index;
};

//  texts[0] slots[0] texts[1] slots[1] ... texts[slots.size()]
struct Template{
    const Message* message;
    std::vector<FixedText> texts;
    std::vector<Slot> slots;

    //  How many times each letter is in the fixed texts.
    std::map<char32_t, size_t> letters;
    size_t letter_count;
};

void append_normalized(FixedText& text, const std::string& str){
    for (char32_t ch : OCR::normalize_utf32(str)){
        text.emplace_back(FixedLetter{ch, {}});
    }
}

Template make_template(const Message& message, const std::string& str){
    Template ret{&message, {FixedText()}, {}, {}, 0};
    size_t position = 0;
    while (true){
        const size_t start = str.find('{', position);
        append_normalized(ret.texts.back(), str.substr(position, start == std::string::npos ? start : start - position));
        if (start == std::string::npos){
            break;
        }
        const size_t end = str.find('}', start);
        if (end == std::string::npos){
            throw ParseException("Invalid battle message: " + str);
        }
        const std::string tag = str.substr(start + 1, end - start - 1);
        const size_t colon = tag.find(':');
        if (tag.starts_with('~')){
            FixedLetter letter{0, {}};
            for (size_t word = 1; word <= tag.size();){
                const size_t word_end = std::min(tag.find('|', word), tag.size());
                letter.words.emplace_back(OCR::normalize_utf32(tag.substr(word, word_end - word)));
                word = word_end + 1;
            }
            ret.texts.back().emplace_back(std::move(letter));
        }else if (colon != std::string::npos){
            ret.slots.emplace_back(Slot{
                NAME_TYPES().get_enum(tag.substr(0, colon)),
                std::stoul(tag.substr(colon + 1))
            });
            ret.texts.emplace_back();
        }else{
            throw ParseException("Invalid battle message: " + str);
        }
        position = end + 1;
    }
    for (const FixedText& text : ret.texts){
        for (const FixedLetter& letter : text){
            if (letter.words.empty()){
                ret.letters[letter.letter]++;
                ret.letter_count++;
            }
        }
    }
    return ret;
}


//  Can this message show up in this format?
bool is_possible(const Template& item, BattleFormat format){
    if (format != BattleFormat::SINGLES || item.message->type != BattleEventType::SENT_OUT){
        return true;
    }
    const size_t pokemon = std::count_if(item.slots.begin(), item.slots.end(), [](const Slot& slot){
        return slot.type == NameType::POKEMON;
    });
    return pokemon <= 1;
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
        std::u32string ret = original.substr(origins[start], origins[end - 1] - origins[start] + 1);
        std::replace(ret.begin(), ret.end(), U'\n', U' ');
        return utf32_to_str(ret);
    }
};


//  Costs of matching the rest of a fixed text, for each position in the input where it can start.
//  `costs` starts with the cost of what is after the fixed text, and ends with the cost
//  including it.
void match_fixed_text(const FixedText& text, const std::u32string& input, std::vector<double>& costs){
    std::vector<double> next;
    //  Letters in the input that aren't in the message.
    auto skip_letters = [&]{
        for (size_t i = input.size(); i-- > 0;){
            costs[i] = std::min(costs[i], costs[i + 1] + 1);
        }
    };
    skip_letters();
    for (size_t t = text.size(); t-- > 0;){
        next = costs;
        if (!text[t].words.empty()){
            for (size_t i = 0; i <= input.size(); i++){
                costs[i] = next[i] + 1;
                for (const std::u32string& word : text[t].words){
                    if (input.compare(i, word.size(), word) == 0){
                        costs[i] = std::min(costs[i], next[i + word.size()]);
                    }
                }
            }
        }else{
            costs[input.size()] = next[input.size()] + 1;
            for (size_t i = 0; i < input.size(); i++){
                costs[i] = std::min(
                    next[i] + 1,
                    next[i + 1] + (input[i] == text[t].letter ? 0 : 1)
                );
            }
        }
        skip_letters();
    }
}


}


struct BattleTextParser::LanguageTexts{
    std::vector<Template> templates;
    std::vector<Template> popups;
    std::map<NameType, NameDictionary> names;
    std::vector<std::u32string> titles;     //  Normalized.
};


namespace{


//  Match one text against the templates of a language.
class Matcher{
public:
    Matcher(const std::map<NameType, NameDictionary>& names, const std::string& text)
        : m_names(names)
        , m_input(text)
        , m_size(m_input.normalized.size())
        , m_max_cost(MAX_BATTLE_TEXT_ERROR * (double)m_size)
    {
        for (char32_t letter : m_input.normalized){
            m_letters[letter]++;
        }
    }

    //  The number of letters of the template that the input doesn't have, wherever they are.
    //  The template can't cost less than this. It is much faster than lower_bound().
    size_t missing_letters(const Template& item) const{
        size_t missing = 0;
        for (const auto& letter : item.letters){
            auto iter = m_letters.find(letter.first);
            const size_t available = iter == m_letters.end() ? 0 : iter->second;
            missing += letter.second - std::min(letter.second, available);
        }
        return missing;
    }

    //  The lowest cost that the template can have, if every name is a known one.
    double lower_bound(const Template& item) const{
        std::vector<double> costs = end_costs();
        for (size_t t = item.texts.size(); t-- > 0;){
            match_fixed_text(item.texts[t], m_input.normalized, costs);
            if (t > 0){
                skip_name(costs, item.slots[t - 1].type);
            }
        }
        return costs[0];
    }

    //  Try the template, and keep it if it is the best one so far.
    //  Without `fix_names`, a name with a wrong letter counts as an unknown name. This is much faster.
    //  `need_fixed_text`: some of the text that isn't a name must be there too.
    void match(const Template& item, bool fix_names, bool need_fixed_text = true){
        m_fix_names = fix_names;

        //  m_rest[t][i]: the lowest cost of matching everything after texts[t], from position i.
        //  m_from[t][i]: same, but including texts[t]. Both leave out the cost of the names.
        m_rest.resize(item.texts.size());
        m_from.resize(item.texts.size());
        std::vector<double> costs = end_costs();
        for (size_t t = item.texts.size(); t-- > 0;){
            m_rest[t] = costs;
            match_fixed_text(item.texts[t], m_input.normalized, costs);
            m_from[t] = costs;
            if (t > 0){
                skip_name(costs, item.slots[t - 1].type);
            }
        }

        m_solutions.clear();
        const double total = solve(item, 0, 0).cost;
        if (total >= m_best_cost || total > m_max_cost){
            return;
        }
        std::vector<Name> found;
        double fixed_cost = total;
        size_t position = 0;
        for (size_t t = 0; t < item.slots.size(); t++){
            const Name& name = solve(item, t, position).name;
            found.emplace_back(name);
            fixed_cost -= name.cost;
            position = name.end;
        }
        //  A name alone isn't a message, even if the rest of "Go! Garchomp!" is short.
        if (need_fixed_text && fixed_cost * 2 > (double)item.letter_count + 0.001){
            return;
        }
        const bool all_unknown = !found.empty() && std::all_of(found.begin(), found.end(), [](const Name& name){
            return name.slug.empty();
        });
        if (need_fixed_text && all_unknown &&
            item.letter_count <= SHORT_MESSAGE_LETTERS && !m_input.has_exclamation_mark()
        ){
            return;
        }
        m_best_cost = total;
        m_best = &item;
        m_best_names = std::move(found);
    }

    //  A template that costs this much or more can't be the best one.
    double max_cost() const{ return std::min(m_best_cost, m_max_cost); }
    bool empty() const{ return m_size == 0; }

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
        event.error = m_best_cost / (double)m_size;

        std::map<size_t, BattleEventName> names;
        for (size_t c = 0; c < m_best_names.size(); c++){
            const Name& name = m_best_names[c];
            const Slot& slot = m_best->slots[c];
            BattleEventName item;
            item.type = slot.type;
            item.text = m_input.original_text(name.start, name.end);
            item.slug = name.slug;
            item.exact = !name.slug.empty() && name.cost <= (double)(name.end - name.start) * NAME_LETTER_COST;
            if (slot.type == NameType::POKEMON){
                item.side = message.pokemon_side(slot.index);
            }
            //  A name that is twice in the message only counts once.
            names.emplace(slot.index, std::move(item));
        }
        for (auto& item : names){
            event.names.emplace_back(std::move(item.second));
        }
        return event;
    }

private:
    struct Name{
        size_t start = 0;
        size_t end = 0;
        double cost = 0;
        std::string slug;
    };

    //  The message must end where the text ends.
    std::vector<double> end_costs() const{
        std::vector<double> costs(m_size + 1, IMPOSSIBLE);
        costs[m_size] = 0;
        return costs;
    }

    //  The most letters that a name can have in the input.
    size_t max_letters(NameType type) const{
        switch (type){
        case NameType::NUMBER:
            return 3;
        case NameType::TRAINER:
            return MAX_FREE_NAME_LENGTH * m_input.max_letters_per_character;
        case NameType::POKEMON:
            return std::max(
                MAX_FREE_NAME_LENGTH * m_input.max_letters_per_character,
                m_names.at(type).max_length() + 2
            );
        default:
            return m_names.at(type).max_length() + 2;
        }
    }

    //  A name takes at least one letter.
    void skip_name(std::vector<double>& costs, NameType type) const{
        const size_t letters = max_letters(type);
        for (size_t i = 0; i <= m_size; i++){
            double best = IMPOSSIBLE;
            for (size_t end = i + 1; end <= std::min(m_size, i + letters); end++){
                best = std::min(best, costs[end]);
            }
            costs[i] = best;
        }
    }

    static double free_letter_cost(NameType type){
        switch (type){
        case NameType::NUMBER:
            return 0;
        case NameType::POKEMON:
        case NameType::TRAINER:
            return FREE_NAME_COST;
        default:
            return UNKNOWN_NAME_COST;
        }
    }

    //  Read the letters from `start` to `end` as a name. Returns false if it can't cost less than `limit`.
    bool read_name(Name& name, NameType type, size_t start, size_t end, double limit){
        const double letters = (double)(end - start);
        const double unknown = letters * free_letter_cost(type);
        const double base = letters * NAME_LETTER_COST;
        if (base >= limit){
            return false;
        }

        name = Name{start, end, base, ""};
        auto dictionary = m_names.find(type);
        if (dictionary == m_names.end()){
            name.cost += unknown;
            return name.cost < limit;
        }

        const std::u32string text = m_input.normalized.substr(start, end - start);
        if (const std::string* slug = dictionary->second.find(text)){
            name.slug = *slug;
            return true;
        }

        if (!m_fix_names){
            name.cost += unknown;
            return name.cost < limit;
        }

        //  It has at least one wrong letter, or it is an unknown name.
        if (base + std::min(1.0, unknown) >= limit){
            return false;
        }
        auto [iter, is_new] = m_closest_names[type].try_emplace(text, IMPOSSIBLE, "");
        if (is_new){
            iter->second.first = dictionary->second.find_closest(text, iter->second.second);
        }
        if (iter->second.first <= unknown){
            name.cost += iter->second.first;
            name.slug = iter->second.second;
        }else{
            name.cost += unknown;
        }
        return name.cost < limit;
    }

    //  The best way to match texts[t] and everything after it, from a position.
    struct Solution{
        double cost = IMPOSSIBLE;
        Name name;      //  The name after texts[t].
    };

    const Solution& solve(const Template& item, size_t t, size_t position){
        auto iter = m_solutions.find({t, position});
        if (iter != m_solutions.end()){
            return iter->second;
        }

        Solution ret;
        if (t == item.slots.size()){
            ret.cost = m_from[t][position];
        }else{
            const NameType type = item.slots[t].type;
            const std::vector<double> ends = match_fixed_text_forwards(item.texts[t], position);
            const double budget = m_from[t][position] + SPLIT_SLACK;
            const size_t letters = max_letters(type);

            //  Every place where the name can be, starting with the ones that fit best.
            std::vector<std::pair<double, Name>> places;
            for (size_t start = position; start < m_size; start++){
                const double text_cost = ends[start - position];
                if (text_cost + m_rest[t][start] > budget){
                    continue;
                }
                for (size_t end = start + 1; end <= std::min(m_size, start + letters); end++){
                    const double lowest = text_cost + m_from[t + 1][end];
                    if (lowest <= budget){
                        places.emplace_back(lowest, Name{start, end, 0, ""});
                    }
                }
            }
            std::stable_sort(places.begin(), places.end(), [](const auto& x, const auto& y){
                return x.first < y.first;
            });

            //  A solution that isn't better than the best template is of no use.
            double limit = max_cost();
            for (auto& [lowest, name] : places){
                if (lowest >= limit){
                    break;
                }
                if (!read_name(name, type, name.start, name.end, limit - lowest)){
                    continue;
                }
                const double cost = ends[name.start - position] + name.cost + solve(item, t + 1, name.end).cost;
                if (cost < limit){
                    limit = cost;
                    ret.cost = cost;
                    ret.name = std::move(name);
                }
            }
        }
        return m_solutions.emplace(std::pair(t, position), std::move(ret)).first->second;
    }

    //  The cost of matching the fixed text with the first letters from this position, for each
    //  number of letters.
    std::vector<double> match_fixed_text_forwards(const FixedText& text, size_t position) const{
        const size_t remaining = m_size - position;
        std::vector<double> costs(remaining + 1);
        for (size_t i = 0; i <= remaining; i++){
            costs[i] = (double)i;
        }
        std::vector<double> previous;
        for (const FixedLetter& letter : text){
            previous = costs;
            for (size_t i = 0; i <= remaining; i++){
                costs[i] = previous[i] + 1;
                if (!letter.words.empty()){
                    for (const std::u32string& word : letter.words){
                        const size_t length = word.size();
                        if (length <= i && m_input.normalized.compare(position + i - length, length, word) == 0){
                            costs[i] = std::min(costs[i], previous[i - length]);
                        }
                    }
                }else{
                    if (i > 0){
                        const bool same = m_input.normalized[position + i - 1] == letter.letter;
                        costs[i] = std::min(costs[i], previous[i - 1] + (same ? 0 : 1));
                    }
                }
                if (i > 0){
                    costs[i] = std::min(costs[i], costs[i - 1] + 1);
                }
            }
        }
        return costs;
    }

private:
    const std::map<NameType, NameDictionary>& m_names;
    const InputText m_input;
    const size_t m_size;
    const double m_max_cost;
    std::map<char32_t, size_t> m_letters;

    //  Cost and slug of the closest known name to a text.
    std::map<NameType, std::unordered_map<std::u32string, std::pair<double, std::string>>> m_closest_names;

    //  For the template that match() is on.
    bool m_fix_names = false;
    std::vector<std::vector<double>> m_rest;
    std::vector<std::vector<double>> m_from;
    std::map<std::pair<size_t, size_t>, Solution> m_solutions;

    double m_best_cost = IMPOSSIBLE;
    const Template* m_best = nullptr;
    std::vector<Name> m_best_names;
};


//  When a Pokemon with a title is sent out, the game writes the title next to its name, e.g.
//  "Go! Pikachu the Rank Master!". Remove the title that fits best from the text.
//  Returns false if there is none.
bool remove_title(const std::vector<std::u32string>& titles, std::string& text){
    const InputText input(text);
    const size_t size = input.normalized.size();

    auto is_latin_letter = [](char32_t ch){
        return ch < 0x250 && !OCR::normalize_utf32(utf32_to_str(std::u32string(1, ch))).empty();
    };

    size_t best = 0;    //  Correct letters
    size_t best_start = 0;
    size_t best_end = 0;
    for (const std::u32string& title : titles){
        //  Number of wrong letters, and where the title starts, for each place where it can end.
        std::vector<std::pair<size_t, size_t>> costs(size + 1);
        for (size_t i = 0; i <= size; i++){
            costs[i] = {0, i};
        }
        std::vector<std::pair<size_t, size_t>> previous;
        for (char32_t letter : title){
            previous = costs;
            costs[0].first++;
            for (size_t i = 1; i <= size; i++){
                const bool same = input.normalized[i - 1] == letter;
                costs[i] = std::min({
                    std::pair<size_t, size_t>(previous[i - 1].first + (same ? 0 : 1), previous[i - 1].second),
                    std::pair<size_t, size_t>(previous[i].first + 1, previous[i].second),
                    std::pair<size_t, size_t>(costs[i - 1].first + 1, costs[i - 1].second),
                });
            }
        }

        for (size_t end = 1; end <= size; end++){
            const size_t cost = costs[end].first;
            const size_t start = costs[end].second;
            if (cost > title.size() / 6 || start >= end || title.size() - cost <= best){
                continue;
            }

            //  It can't be a part of a longer word.
            const size_t first = input.origins[start];
            const size_t last = input.origins[end - 1];
            if (first > 0 && is_latin_letter(input.original[first - 1]) && is_latin_letter(input.original[first])){
                continue;
            }
            if (
                last + 1 < input.original.size() &&
                is_latin_letter(input.original[last]) && is_latin_letter(input.original[last + 1])
            ){
                continue;
            }

            best = title.size() - cost;
            best_start = first;
            best_end = last + 1;
        }
    }
    if (best == 0){
        return false;
    }

    std::u32string str = input.original;
    str.erase(best_start, best_end - best_start);
    text = utf32_to_str(str);
    return true;
}


NameDictionary load_names(const std::string& filename, const std::string& language){
    const JsonValue json = load_json_file(RESOURCE_PATH() + filename);
    return NameDictionary(json.to_object_throw().get_object_throw(language));
}


}


const std::string& battle_event_type_slug(BattleEventType type){
    return EVENT_TYPES().get_string(type);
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
    for (size_t c = 0; c < names.size(); c++){
        const BattleEventName& item = names[c];
        ret += c == 0 ? ": " : ", ";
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
            ret->templates.emplace_back(make_template(item.second, text.to_string_throw()));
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

    const JsonValue species = load_json_file(RESOURCE_PATH() + "Pokemon/PokemonNameOCR/PokemonOCR-" + code + ".json");
    ret->names.emplace(NameType::POKEMON,   NameDictionary(species.to_object_throw()));

    const JsonValue titles = load_json_file(RESOURCE_PATH() + "PokemonChampions/BattleTitles.json");
    for (const JsonValue& title : titles.to_object_throw().get_array_throw(code)){
        ret->titles.emplace_back(OCR::normalize_utf32(title.to_string_throw()));
    }

    texts = std::move(ret);
    return *texts;
}

std::optional<BattleEvent> BattleTextParser::parse(
    Language language, const std::string& text, BattleFormat format
) const{
    const LanguageTexts& data = texts(language);
    std::optional<BattleEvent> ret = parse(data, text, format);
    if (!ret || ret->type == BattleEventType::SENT_OUT){
        //  At most two Pokemon are sent out at once.
        std::string without_titles = text;
        for (size_t c = 0; c < 2 && remove_title(data.titles, without_titles); c++){
            std::optional<BattleEvent> event = parse(data, without_titles, format);
            if (event && event->type == BattleEventType::SENT_OUT && (!ret || event->error < ret->error)){
                ret = std::move(event);
            }
        }
    }
    if (ret){
        ret->text = text;
        std::replace(ret->text.begin(), ret->text.end(), '\n', ' ');
    }
    return ret;
}

std::optional<BattleEvent> BattleTextParser::parse(
    const LanguageTexts& data, const std::string& text, BattleFormat format
){
    Matcher matcher(data.names, text);
    if (matcher.empty()){
        return std::nullopt;
    }

    //  Group the templates by how many of their letters aren't in the text. That is fast, and it
    //  rules out most of them once there is a good match.
    std::map<size_t, std::vector<const Template*>> groups;
    for (const Template& item : data.templates){
        if (is_possible(item, format)){
            groups[matcher.missing_letters(item)].emplace_back(&item);
        }
    }

    //  Try the closest templates first, and stop once the rest can't be better.
    //  This doesn't fix the names yet. It often finds the right template already, and then there
    //  is little left to try with the names fixed.
    std::vector<std::pair<double, const Template*>> tried;
    for (const auto& group : groups){
        if ((double)group.first >= matcher.max_cost()){
            break;
        }
        const size_t start = tried.size();
        for (const Template* item : group.second){
            const double cost = matcher.lower_bound(*item);
            if (cost < matcher.max_cost()){
                tried.emplace_back(cost, item);
            }
        }
        std::sort(tried.begin() + start, tried.end());
        for (size_t c = start; c < tried.size() && tried[c].first < matcher.max_cost(); c++){
            matcher.match(*tried[c].second, false);
        }
    }

    std::sort(tried.begin(), tried.end());
    for (const auto& item : tried){
        if (item.first >= matcher.max_cost()){
            break;
        }
        matcher.match(*item.second, true);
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
        matcher.match(item, true, false);
    }
    std::optional<BattleEvent> ret = matcher.result();
    if (!ret){
        return std::nullopt;
    }
    for (BattleEventName& name : ret->names){
        if (name.type == NameType::POKEMON){
            name.side = side;
        }else if (name.slug.empty()){
            return std::nullopt;
        }
    }
    ret->text = line0 + " " + line1;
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
                expected[index] = slug.empty() ? name : slug;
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


//  Text with nicknames and OCR errors.
class Test_BattleTextParser_Text : public UnitTest{
public:
    Test_BattleTextParser_Text(
        Language language, const std::string& text, std::string expected,
        BattleFormat format = BattleFormat::UNKNOWN
    )
        : UnitTest(
            "PokemonChampions::BattleTextParser - " + language_data(language).name +
            (format == BattleFormat::UNKNOWN ? "" : ", " + battle_format_name(format)) + ": " + text
        )
        , m_language(language)
        , m_format(format)
        , m_text(text)
        , m_expected(std::move(expected))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const std::optional<BattleEvent> event = BattleTextParser::instance().parse(m_language, m_text, m_format);
        const std::string received = event ? event->to_str() : "";
        if (received != m_expected){
            return "Expected \"" + m_expected + "\", received \"" + received + "\"";
        }
        return true;
    }

private:
    const Language m_language;
    const BattleFormat m_format;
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


void add_tests_BattleTextParser(UnitTestDatabase& database){
    for (Language language : {
        Language::English, Language::Japanese, Language::Spanish, Language::French, Language::German,
        Language::Italian, Language::Korean, Language::ChineseSimplified, Language::ChineseTraditional,
    }){
        database.add<Test_BattleTextParser_AllMessages>(language);
    }

    auto add = [&](Language language, const std::string& text, std::string expected){
        database.add<Test_BattleTextParser_Text>(language, text, std::move(expected));
    };
    add(Language::English, "The opposing Garchomp used\nEarthquake!", "move-used: opponent garchomp, earthquake");
    add(Language::English, "The opposlng Garchornp usedEarthquoke!", "move-used: opponent garchomp, earthquake");
    add(Language::English, "Mr. Bubbles used Protect!", "move-used: own \"Mr. Bubbles\", protect");
    add(Language::English, "The opposing Rex used Fake Out!", "move-used: opponent \"Rex\", fake-out");
    add(Language::English, "Rex flinched and couldn’t move!", "flinched: own \"Rex\"");
    add(Language::English, "The opposing Incineroar fainted!", "fainted: opponent incineroar");
    add(Language::English, "Go! Farigiraf and\nPrimarina!", "sent-out: own farigiraf, own primarina");
    add(Language::English, "hamfree sent out Rillaboom!", "sent-out: \"hamfree\", opponent rillaboom");
    add(Language::English, "Go! Rex the Rank Master!", "sent-out: own \"Rex\"");
    add(Language::English, "Go! Rex!", "sent-out: own \"Rex\"");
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

    //  Only one Pokemon can be sent out in Singles, even if the rest of the text looks like another one.
    database.add<Test_BattleTextParser_Text>(
        Language::English, "The Trainerent ut Polteageist he Sle!", "", BattleFormat::SINGLES
    );
    database.add<Test_BattleTextParser_Text>(
        Language::English, "hamfree sent out Rillaboom!",
        "sent-out: \"hamfree\", opponent rillaboom", BattleFormat::SINGLES
    );

    //  Not battle messages.
    add(Language::English, "Archaludon", "");
    add(Language::English, "The opposing Garchomp", "");
    add(Language::Japanese, "ガブリアス", "");
    add(Language::English, "", "");
    add(Language::English, "Select 4 Pokémon to send into battle.", "");
    add(Language::English, "Communicating... Please stand by.", "");
    //  Something bright behind the text box, and the clock.
    add(Language::English, "goe ", "");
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
    add_popup(Language::English, "Mr. Bubbles’s", "Rocky Helmet", OPPONENT, "item-used: opponent \"Mr. Bubbles\", rocky-helmet");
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
