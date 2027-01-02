/*  Battle Text Parser
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Turn the text of a battle message into an event: which move was used by which Pokemon, who
 *  fainted, what the weather is, and so on.
 *
 *  The game builds each message from a template, like "The opposing {pokemon} used {move}!".
 *  This has the templates of every battle message in every language, and the names that go in
 *  them. So it can fix most OCR errors: it looks for the message that needs the fewest changes to
 *  become the text it is given.
 *
 *  It does the same for the popups that show an Ability or an item.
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


//  What a message says. The comment has what `BattleEvent::value` is, if it has one.
enum class BattleEventType{
    OTHER,                  //  Any other message. Use `BattleEvent::label` to tell which.

    MOVE_USED,
    FAINTED,
    SENT_OUT,
    WITHDREW,               //  Called back by the Trainer, or by a move like U-turn.
    DRAGGED_OUT,            //  Forced in by a move like Roar.
    MEGA_EVOLUTION_STARTED, //  The Mega Stone reacts. The next message is MEGA_EVOLVED.
    MEGA_EVOLVED,
    FLINCHED,

    STATUS_INFLICTED,       //  poison, bad-poison, burn, paralysis, freeze, sleep
    STATUS_CURED,           //  Same, or empty if the message doesn't say.
    CANT_MOVE,              //  paralysis, freeze, sleep, infatuation, recharge, focus-punch
    CONDITION_STARTED,      //  confusion, taunt, encore, leech-seed, substitute, bound, ...
    CONDITION_ACTIVE,
    CONDITION_ENDED,
    NO_EFFECT,              //  The status or condition has no effect on this Pokemon.
    DAMAGED,                //  What did it: burn, poison, sandstorm, recoil, stealth-rock, ...
    HEALED,

    WEATHER_STARTED,        //  sun, rain, sandstorm, snow
    WEATHER_ENDED,
    WEATHER_SUPPRESSED,
    TERRAIN_STARTED,        //  electric, grassy, misty, psychic
    TERRAIN_ENDED,
    FIELD_STARTED,          //  trick-room, gravity, wonder-room, magic-room
    FIELD_ENDED,
    SIDE_STARTED,           //  reflect, light-screen, tailwind, spikes, stealth-rock, ...
    SIDE_ENDED,
    SIDES_SWAPPED,          //  Court Change: the effects on each side of the field.
    BLOWN_AWAY,             //  Rapid Spin removed the effect of the move in the message.
    POSITIONS_SWAPPED,      //  Ally Switch

    STAT_CHANGED,           //  +1, +2, +3, -1, -2, -3, max-attack
    STAT_LIMIT,             //  max, min
    STATS_RESET,            //  lowered: only the lowered ones. Of all the Pokemon if there is no name.
    STATS_INVERTED,
    STATS_SWAPPED,          //  attack, defense: this one and its special version, with the target.
    STATS_COPIED,           //  From the second Pokemon, or from the ally if there is only one.

    EFFECTIVENESS,          //  super-effective, extremely-effective, not-very-effective,
                            //  mostly-ineffective, no-effect
    CRITICAL_HIT,
    ONE_HIT_KO,
    HIT_COUNT,
    MISSED,
    MOVE_FAILED,
    PROTECTED,
    ENDURED,

    ITEM_USED,              //  It can also be an item that isn't used up, like Leftovers.
    ITEM_REVEALED,
    ITEM_LOST,              //  stolen: by the first Pokemon. eaten: by it, from an unnamed target.
                            //  given: from the first Pokemon to the second one.
    ITEM_GAINED,
    ITEMS_SWAPPED,          //  With the target. Then there is an ITEM_GAINED for each item.
    ABILITY_REVEALED,
    FORM_CHANGED,
    TRANSFORMED,
    REVIVED,
    TYPE_CHANGED,

    BATTLE_ENDED,           //  win, loss, draw, no-contest, forfeit, timeout (if it doesn't say whose)
};

//  e.g. "move-used" for `MOVE_USED`.
const std::string& battle_event_type_slug(BattleEventType type);


enum class BattleSide{
    NONE,       //  The message isn't about one side.
    OWN,
    OPPONENT,
};


//  A name in a message.
struct BattleEventName{
    enum class Type{
        POKEMON,
        MEGA,       //  What a Pokemon Mega Evolved into, without the "Mega".
        MOVE,
        ITEM,
        ABILITY,
        TYPE,
        STAT,
        TRAINER,    //  An event leaves these out. The game writes "the Trainer" if it hides their names.
        TITLE,      //  Same. It is next to the name of a Pokemon that is sent out.
        NUMBER,
    };
    Type type;

    //  The name as it is in the text, with the OCR errors.
    std::string text;

    //  Slug of the name. Empty for a number.
    //  For a Pokemon, it is the slug of the species, not of the form.
    //  For MEGA it is the slug of the species too, or e.g. "charizard-mega-x" if the text has the X.
    std::string slug;

    //  For a Pokemon: which side it is on. `NONE` if the message doesn't tell.
    BattleSide side = BattleSide::NONE;
};


struct BattleEvent{
    BattleEventType type = BattleEventType::OTHER;

    //  More about the event. See the comments in `BattleEventType`.
    std::string value;

    //  The side of the field, for a message like "A tailwind started blowing on your side!"
    BattleSide side = BattleSide::NONE;

    //  The names in the message. If there are two Pokemon, the first one is usually the one that the
    //  message is about. But when one does something to the other, it is the one that does it:
    //      ITEM_LOST, ITEM_REVEALED, and the "curse" of CONDITION_STARTED.
    std::vector<BattleEventName> names;

    //  The label that the game uses for this message, e.g. "BTL_STRID_SET_ShrinkExe_E".
    std::string label;

    //  The text that this was read from, on one line.
    std::string text;

    //  How different the text is from the message: 0 if it is the same, up to `MAX_BATTLE_TEXT_ERROR`.
    double error = 0;

    //  The nth name of this type, or nullptr if there are fewer.
    const BattleEventName* name(BattleEventName::Type type, size_t index = 0) const;
    const BattleEventName* pokemon() const{ return name(BattleEventName::Type::POKEMON); }

    //  One line for the logs, e.g. "move-used: opponent garchomp, earthquake".
    std::string to_str() const;
};

constexpr double MAX_BATTLE_TEXT_ERROR = 0.27;


//  Something that isn't about one Pokemon.
struct FieldEffect{
    enum class Type{
        WEATHER,
        TERRAIN,
        FIELD,      //  Trick Room, Gravity, ...
        SIDE,       //  Tailwind, Stealth Rock, ...
    };
    Type type;
    //  Same as `BattleEvent::value` for the message that starts it, e.g. "snow" or "trick-room".
    std::string value;

    bool operator==(const FieldEffect&) const = default;
};
const EnumStringMap<FieldEffect::Type>& FIELD_EFFECT_TYPE_SLUGS();


//  This doesn't know nicknames: a message only fits if its Pokemon has the name of its species.
//  Thread-safe.
class BattleTextParser{
public:
    static const BattleTextParser& instance();
    ~BattleTextParser();

    //  Read a whole message. It can be on more than one line.
    //  Returns nothing if the text isn't close enough to any message.
    std::optional<BattleEvent> parse(Language language, const std::string& text) const;

    //  Read the popup of an Ability (`ABILITY_REVEALED`) or of an item (`ITEM_USED`), from its two lines.
    //  Its text doesn't tell the side of the Pokemon. So give the side of the screen that it is on.
    //  Returns nothing if it isn't a known Ability or item.
    std::optional<BattleEvent> parse_popup(
        Language language,
        const std::string& line0, const std::string& line1,
        BattleSide side
    ) const;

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
