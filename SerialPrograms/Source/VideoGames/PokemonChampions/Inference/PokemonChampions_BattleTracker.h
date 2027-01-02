/*  Battle Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Keep track of the state of a battle: put together the messages and popups from
 *  `BattleTextReader`, and the plates from `BattleHudReader`.
 *
 *  It only knows what was on the screen, and doesn't work out anything from the rules of the game: stat
 *  stages, how many layers of Spikes there are, if an item is used up, which Ability a Pokemon has after a
 *  Skill Swap... That is for the programs that read the log, which has every message.
 *
 *  It tells the Pokemon of a side apart by their species, so nicknames have to be off.
 *
 *  Illusion isn't handled: a Zoroark is taken for the Pokemon that it looks like, and what it did stays
 *  on that one, even after the illusion ends.
 */

#ifndef PokemonAutomation_PokemonChampions_BattleTracker_H
#define PokemonAutomation_PokemonChampions_BattleTracker_H

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "PokemonChampions_BattleFormatReader.h"
#include "PokemonChampions_BattleHudReader.h"
#include "PokemonChampions_BattleTextParser.h"
#include "PokemonChampions_FieldEffectReader.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonChampions{


struct TrackedPokemon{
    //  Unique in the battle.
    size_t id = 0;

    //  Slugs.
    std::string species;
    std::string form;

    //  It was sent out at least once.
    bool seen = false;
    bool fainted = false;
    //  It is on the field. `slot` is where, if its plate was on the screen since it was sent out.
    bool active = false;
    std::optional<BattleSlot> slot;

    //  Negative if unknown. It is full when it is sent out for the first time.
    double hp_ratio = -1;
    int hp = -1;
    int max_hp = -1;
    StatusCondition status = StatusCondition::NONE;

    //  The game can only tell a few forms apart by their sprite. So `form` can miss the Mega.
    bool mega = false;

    //  These end when it leaves the field.
    std::set<std::string> conditions;

    //  What it showed so far, without duplicates. It may not have it anymore, or it can be from another
    //  Pokemon, e.g. after Knock Off, Skill Swap or Transform.
    std::vector<std::string> moves;
    std::vector<std::string> items;
    std::vector<std::string> abilities;

    //  In English, e.g. "Mega Garchomp".
    std::string display_name() const;
    //  e.g. "120/183 (66%)" for yours and "66%" for the opponent's.
    std::string hp_to_str() const;
    //  One line with everything that is known.
    //  `show_slot`: also write if it is on the left or on the right, as on the screen: "Garchomp (left): 100%".
    std::string to_str(bool show_slot) const;

    //  It left the field.
    void leave();
};


//  Weather, terrain, Trick Room, Tailwind, Spikes...
struct TrackedEffect{
    //  The last turn that it is there. 0 if this isn't known.
    size_t last_turn = 0;
    int total_turns = 0;
};
//  By slug.
using TrackedEffects = std::map<std::string, TrackedEffect>;


struct TrackedSide{
    std::vector<TrackedPokemon> pokemon;
    TrackedEffects effects;
};


class BattleTracker{
public:
    //  `opponent_team`: form slugs from the team preview. Leave out the ones that aren't known.
    //  If all of them are known, the opponent can't have any other species.
    BattleTracker(BattleFormat format, const std::vector<std::string>& opponent_team);

    //  It is your turn to choose what to do. Returns the number of the turn, from 1.
    size_t start_turn();
    size_t turn() const{ return m_turn; }

    void apply(const BattleEvent& event);

    //  Put a Pokemon in the slot that its plate is in.
    //  Returns the Pokemon, or nullptr if the plate isn't enough to tell which one it is.
    const TrackedPokemon* apply(BattleSlot slot, const BattlePokemon& pokemon);

    //  Same, but only if it is on the field, and has more HP than it had. Otherwise, returns nullptr.
    //  This is for a plate with an HP bar that already goes down. It can't show too much HP. So if it has
    //  more than before, the Pokemon was healed while its plate was hidden, e.g. by Regenerator.
    const TrackedPokemon* apply_if_healed(BattleSlot slot, const BattlePokemon& pokemon);

    //  An effect that a menu shows. Its turns are the ones that are left in turn(). So if the next turn
    //  is about to start, call start_turn() first.
    //  Returns a line for the log, or nothing if this isn't new.
    std::string apply(const FieldEffectTurns& shown);

    //  Every plate is on the screen: the Pokemon that aren't there are not on the field.
    void set_active_slots(const BattleHud& hud);

    const TrackedSide& side(BattleSide side) const{ return m_sides[side == BattleSide::OPPONENT]; }

    //  At most one.
    const TrackedEffects& weather() const{ return m_weather; }
    const TrackedEffects& terrain() const{ return m_terrain; }
    //  The other effects on the whole field.
    const TrackedEffects& field_effects() const{ return m_field_effects; }

    //  Same as `BattleEvent::value` for `BATTLE_ENDED`. Empty until the game says it.
    const std::string& result() const{ return m_result; }
    //  "win" or "loss" if one side has no Pokemon left. Empty otherwise, or if the format is unknown.
    std::string result_from_faints() const;

    //  The whole state, on several lines.
    std::string to_str() const;

private:
    TrackedSide& side(BattleSide side){ return m_sides[side == BattleSide::OPPONENT]; }

    TrackedPokemon& add_pokemon(BattleSide side, TrackedPokemon pokemon);

    TrackedPokemon* find_species(BattleSide side, const std::string& species);
    //  Find the Pokemon that a message is about. Adds it if it is new.
    //  Returns nullptr if there is no name, if the message doesn't tell its side, or if the name was misread:
    //  it isn't in the opponent's team, and the whole team is known.
    TrackedPokemon* find(const BattleEventName* name);

    //  Find the Pokemon that is on the plate.
    TrackedPokemon* find_plate(BattleSlot slot, const BattlePokemon& pokemon);

    void send_out(BattleSide side, TrackedPokemon& pokemon);

    //  e.g. "Aurora Veil 7/8"
    std::string effect_to_str(const std::string& name, const TrackedEffect& effect) const;

    void apply_pokemon(const BattleEvent& event, TrackedPokemon& pokemon);
    void apply_item(const BattleEvent& event);

private:
    const BattleFormat m_format;
    const bool m_opponent_team_complete;

    size_t m_turn = 0;
    size_t m_next_id = 0;
    std::array<TrackedSide, 2> m_sides;
    TrackedEffects m_weather;
    TrackedEffects m_terrain;
    TrackedEffects m_field_effects;
    std::string m_result;
};


void add_tests_BattleTracker(UnitTestDatabase& database);


}
}
}
#endif
