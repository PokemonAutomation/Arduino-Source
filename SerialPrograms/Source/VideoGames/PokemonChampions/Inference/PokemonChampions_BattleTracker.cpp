/*  Battle Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include "Common/Cpp/Strings/StringTools.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Pokemon/Resources/Pokemon_PokemonForms.h"
#include "PokemonChampions_BattleTracker.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

using NameType = BattleEventName::Type;

std::string species_of(const std::string& form_slug){
    const Pokemon::PokemonForm* form = Pokemon::get_pokemon_form(form_slug);
    return form == nullptr ? form_slug : form->species();
}

//  e.g. "dragon-claw" -> "Dragon Claw"
std::string slug_to_title(const std::string& slug){
    return StringTools::capitalize(StringTools::replace(slug, "-", " "));
}

void add_shown(std::vector<std::string>& shown, const std::string& slug){
    if (std::find(shown.begin(), shown.end(), slug) == shown.end()){
        shown.emplace_back(slug);
    }
}

}



std::string TrackedPokemon::display_name() const{
    std::string ret = champions_form_display_name(form.empty() ? species : form);
    if (mega && !ret.starts_with("Mega ")){
        ret = "Mega " + ret;
    }
    return ret;
}

std::string TrackedPokemon::hp_to_str() const{
    if (hp_ratio < 0){
        return "HP unknown";
    }
    //  At least 1% if there is any HP left, as in the game.
    int percent = (int)std::lround(hp_ratio * 100);
    if (percent == 0 && hp_ratio > 0){
        percent = 1;
    }
    if (hp >= 0 && max_hp > 0){
        return std::format("{}/{} ({}%)", hp, max_hp, percent);
    }
    return std::format("{}%", percent);
}

std::string TrackedPokemon::to_str(bool show_slot) const{
    std::string ret = display_name();
    if (show_slot && active && slot){
        const bool left = *slot == BattleSlot::OWN_LEFT || *slot == BattleSlot::OPPONENT_LEFT;
        ret += left ? " (left)" : " (right)";
    }
    ret += ": ";
    if (!seen){
        return ret + "not seen yet";
    }
    ret += fainted ? "fainted" : hp_to_str();
    if (!fainted && status != StatusCondition::NONE){
        ret += ", " + STATUS_CONDITION_SLUGS().get_string(status);
    }
    if (!conditions.empty()){
        ret += ", " + StringTools::join(conditions, ", ");
    }
    if (!moves.empty()){
        ret += " | Moves: " + StringTools::join(moves, ", ", slug_to_title);
    }
    if (!items.empty()){
        ret += " | Items: " + StringTools::join(items, ", ", slug_to_title);
    }
    if (!abilities.empty()){
        ret += " | Abilities: " + StringTools::join(abilities, ", ", slug_to_title);
    }
    return ret;
}

void TrackedPokemon::leave(){
    active = false;
    slot.reset();
    conditions.clear();
}



BattleTracker::BattleTracker(BattleFormat format, const std::vector<std::string>& opponent_team)
    : m_format(format)
    , m_opponent_team_complete(opponent_team.size() >= TEAM_PREVIEW_SLOTS)
{
    for (const std::string& slug : opponent_team){
        TrackedPokemon pokemon;
        pokemon.species = species_of(slug);
        pokemon.form = slug;
        add_pokemon(BattleSide::OPPONENT, std::move(pokemon));
    }
}

TrackedPokemon& BattleTracker::add_pokemon(BattleSide pokemon_side, TrackedPokemon pokemon){
    pokemon.id = m_next_id++;
    std::vector<TrackedPokemon>& team = side(pokemon_side).pokemon;
    team.emplace_back(std::move(pokemon));
    return team.back();
}


TrackedPokemon* BattleTracker::find_species(BattleSide pokemon_side, const std::string& species){
    for (TrackedPokemon& pokemon : side(pokemon_side).pokemon){
        if (pokemon.species == species){
            return &pokemon;
        }
    }
    return nullptr;
}

TrackedPokemon* BattleTracker::find(const BattleEventName* name){
    if (name == nullptr || name->side == BattleSide::NONE){
        return nullptr;
    }
    if (TrackedPokemon* pokemon = find_species(name->side, name->slug)){
        return pokemon;
    }
    if (name->side == BattleSide::OPPONENT && m_opponent_team_complete){
        return nullptr;
    }
    TrackedPokemon pokemon;
    pokemon.species = name->slug;
    return &add_pokemon(name->side, std::move(pokemon));
}

void BattleTracker::send_out(BattleSide pokemon_side, TrackedPokemon& pokemon){
    //  In Doubles, the messages say who leaves.
    if (m_format == BattleFormat::SINGLES){
        for (TrackedPokemon& item : side(pokemon_side).pokemon){
            if (&item != &pokemon && item.active){
                item.leave();
            }
        }
    }

    pokemon.leave();
    pokemon.seen = true;
    pokemon.active = true;
    pokemon.fainted = false;
}

size_t BattleTracker::start_turn(){
    //  These only last for the turn that they are used on.
    for (TrackedSide& item : m_sides){
        item.effects.erase("wide-guard");
        item.effects.erase("quick-guard");
    }
    m_turn++;

    //  The message that says that it ended is missing.
    for (TrackedEffects* effects : {&m_weather, &m_terrain, &m_field_effects, &m_sides[0].effects, &m_sides[1].effects}){
        std::erase_if(*effects, [&](const auto& item){
            return item.second.last_turn != 0 && item.second.last_turn < m_turn;
        });
    }
    return m_turn;
}

void BattleTracker::apply(const BattleEvent& event){
    switch (event.type){
    case BattleEventType::WEATHER_STARTED:
        m_weather = {{event.value, TrackedEffect()}};
        return;
    case BattleEventType::WEATHER_ENDED:
        m_weather.clear();
        return;
    case BattleEventType::TERRAIN_STARTED:
        m_terrain = {{event.value, TrackedEffect()}};
        return;
    case BattleEventType::TERRAIN_ENDED:
        m_terrain.clear();
        return;
    case BattleEventType::FIELD_STARTED:
        m_field_effects[event.value] = TrackedEffect();
        return;
    case BattleEventType::FIELD_ENDED:
        m_field_effects.erase(event.value);
        return;

    case BattleEventType::SIDE_STARTED:
        if (event.side != BattleSide::NONE){
            side(event.side).effects[event.value] = TrackedEffect();
        }
        return;
    case BattleEventType::SIDE_ENDED:
        if (event.side != BattleSide::NONE){
            side(event.side).effects.erase(event.value);
        }
        return;
    case BattleEventType::SIDES_SWAPPED:
        std::swap(m_sides[0].effects, m_sides[1].effects);
        return;

    case BattleEventType::BATTLE_ENDED:
        m_result = event.value;
        return;

    case BattleEventType::SENT_OUT:
    case BattleEventType::DRAGGED_OUT:
        //  There are two in Doubles, at the start of the battle.
        for (size_t c = 0; const BattleEventName* name = event.name(NameType::POKEMON, c); c++){
            if (TrackedPokemon* pokemon = find(name)){
                const bool first_time = !pokemon->seen;
                send_out(name->side, *pokemon);
                if (first_time){
                    pokemon->hp_ratio = 1;
                }
            }
        }
        return;

    case BattleEventType::CONDITION_STARTED:
    case BattleEventType::CONDITION_ACTIVE:
        if (event.value == "curse"){
            //  It is on the second one.
            if (TrackedPokemon* pokemon = find(event.name(NameType::POKEMON, 1))){
                pokemon->conditions.insert(event.value);
            }
            return;
        }
        break;

    default:
        break;
    }

    if (TrackedPokemon* pokemon = find(event.pokemon())){
        apply_pokemon(event, *pokemon);
    }
    apply_item(event);
}

void BattleTracker::apply_pokemon(const BattleEvent& event, TrackedPokemon& pokemon){
    switch (event.type){
    case BattleEventType::MOVE_USED:{
        if (!pokemon.active){
            //  The message that it was sent out is missing.
            send_out(event.pokemon()->side, pokemon);
        }
        const BattleEventName* move = event.name(NameType::MOVE);
        if (move != nullptr){
            add_shown(pokemon.moves, move->slug);
        }
        return;
    }

    case BattleEventType::FAINTED:
        pokemon.leave();
        pokemon.seen = true;
        pokemon.fainted = true;
        pokemon.hp_ratio = 0;
        pokemon.hp = 0;
        pokemon.status = StatusCondition::NONE;
        return;
    case BattleEventType::REVIVED:
        pokemon.fainted = false;
        //  The message doesn't say how much HP it has.
        pokemon.hp_ratio = -1;
        pokemon.hp = -1;
        return;
    case BattleEventType::WITHDREW:
        pokemon.leave();
        return;

    case BattleEventType::MEGA_EVOLVED:{
        pokemon.mega = true;
        const BattleEventName* mega = event.name(NameType::MEGA);
        for (const std::string& form : {
            mega == nullptr ? "" : mega->slug,
            pokemon.form + "-mega",     //  e.g. "tatsugiri-curly-mega"
            pokemon.species + "-mega",
        }){
            if (form.find("-mega") != std::string::npos && Pokemon::get_pokemon_form(form) != nullptr){
                pokemon.form = form;
                break;
            }
        }
        return;
    }

    case BattleEventType::STATUS_INFLICTED:
        pokemon.status = STATUS_CONDITION_SLUGS().get_enum(event.value, StatusCondition::NONE);
        return;
    case BattleEventType::STATUS_CURED:
        pokemon.status = StatusCondition::NONE;
        return;

    case BattleEventType::CONDITION_STARTED:
    case BattleEventType::CONDITION_ACTIVE:
        pokemon.conditions.insert(event.value);
        return;
    case BattleEventType::CONDITION_ENDED:
        pokemon.conditions.erase(event.value);
        return;
    case BattleEventType::TRANSFORMED:
        //  find_plate() needs this: the plate has the sprite of the other one now.
        pokemon.conditions.insert("transformed");
        return;

    case BattleEventType::BLOWN_AWAY:
        if (const BattleEventName* move = event.name(NameType::MOVE)){
            side(event.pokemon()->side).effects.erase(move->slug);
            //  Anything else than an effect on the side or Leech Seed is a move that traps.
            pokemon.conditions.erase(move->slug == "leech-seed" ? "leech-seed" : "bound");
        }
        return;

    case BattleEventType::ABILITY_REVEALED:{
        const BattleEventName* ability = event.name(NameType::ABILITY);
        const std::string& slug = ability == nullptr ? event.value : ability->slug;
        if (!slug.empty()){
            add_shown(pokemon.abilities, slug);
        }
        return;
    }

    default:
        return;
    }
}

std::string BattleTracker::apply(const FieldEffectTurns& shown){
    const std::string& value = shown.effect.value;
    TrackedEffects* effects = nullptr;
    std::string title;
    std::string name = value;
    switch (shown.effect.type){
    case FieldEffect::Type::WEATHER:
        effects = &m_weather;
        title = "Weather";
        break;
    case FieldEffect::Type::TERRAIN:
        effects = &m_terrain;
        title = "Terrain";
        break;
    case FieldEffect::Type::FIELD:
        effects = &m_field_effects;
        title = "Field";
        name = slug_to_title(value);
        break;
    case FieldEffect::Type::SIDE:{
        //  The menu doesn't say which side it is on. The opponent's effects don't seem to be there.
        const bool opponent =
            side(BattleSide::OPPONENT).effects.contains(value) && !side(BattleSide::OWN).effects.contains(value);
        effects = &side(opponent ? BattleSide::OPPONENT : BattleSide::OWN).effects;
        title = opponent ? "Opponent's side" : "Your side";
        name = slug_to_title(value);
        break;
    }
    }

    const bool only_one = effects == &m_weather || effects == &m_terrain;
    const bool known = effects->contains(value);
    if (only_one && !known){
        effects->clear();
    }
    TrackedEffect& effect = (*effects)[value];
    const std::string before = known ? effect_to_str(name, effect) : "";
    if (shown.turns > 0){
        effect.last_turn = m_turn + shown.turns - 1;
        effect.total_turns = shown.total_turns;
    }
    const std::string after = effect_to_str(name, effect);
    return before == after ? "" : title + ": " + after;
}

std::string BattleTracker::effect_to_str(const std::string& name, const TrackedEffect& effect) const{
    std::string ret = name;
    if (effect.last_turn >= m_turn && effect.last_turn != 0){
        ret += std::format(" {}/{}", effect.last_turn - m_turn + 1, effect.total_turns);
    }
    return ret;
}

void BattleTracker::apply_item(const BattleEvent& event){
    const BattleEventName* first_name = event.name(NameType::POKEMON, 0);
    if (first_name == nullptr){
        return;
    }

    //  Some messages are about an item that isn't one of the names.
    const BattleEventName* item_name = event.name(NameType::ITEM);
    const bool has_value =
        event.type == BattleEventType::ITEM_USED ||
        event.type == BattleEventType::ITEM_REVEALED ||
        event.type == BattleEventType::ITEM_LOST;
    const std::string item = item_name != nullptr ? item_name->slug : has_value ? event.value : "";
    if (item.empty()){
        return;
    }

    //  See `BattleEvent::names` for which Pokemon has the item.
    if (event.value == "eaten"){
        return;     //  The message doesn't name it.
    }
    const BattleEventName* second_name = event.name(NameType::POKEMON, 1);
    const bool is_second = second_name != nullptr && event.value != "given" && (
        event.type == BattleEventType::ITEM_REVEALED || event.type == BattleEventType::ITEM_LOST
    );
    if (TrackedPokemon* pokemon = find(is_second ? second_name : first_name)){
        add_shown(pokemon->items, item);
    }
}


TrackedPokemon* BattleTracker::find_plate(BattleSlot slot, const BattlePokemon& pokemon){
    const BattleSide pokemon_side = battle_slot_side(slot);

    //  What is there already, or could be.
    TrackedPokemon* occupant = nullptr;
    std::vector<TrackedPokemon*> without_slot;
    for (TrackedPokemon& item : side(pokemon_side).pokemon){
        if (item.active && item.slot == slot){
            occupant = &item;
        }
        if (item.active && !item.slot){
            without_slot.emplace_back(&item);
        }
    }

    //  It looks like another Pokemon now.
    if (occupant != nullptr && occupant->conditions.contains("transformed")){
        return occupant;
    }

    //  Forms can have the same sprite. So several sprites can still be a single species.
    std::set<std::string> species;
    for (const std::string& slug : pokemon.candidates){
        species.insert(species_of(slug));
    }
    if (species.size() > 1 || (pokemon_side == BattleSide::OPPONENT && m_opponent_team_complete)){
        //  Only keep the ones that are in the team. If the whole team is known, anything else was misread.
        std::set<std::string> known;
        for (const std::string& slug : species){
            if (find_species(pokemon_side, slug) != nullptr){
                known.insert(slug);
            }
        }
        species = std::move(known);
    }
    if (species.size() != 1){
        if (occupant != nullptr){
            return occupant;
        }
        return without_slot.size() == 1 ? without_slot[0] : nullptr;
    }

    if (TrackedPokemon* found = find_species(pokemon_side, *species.begin())){
        return found;
    }
    TrackedPokemon added;
    added.species = *species.begin();
    return &add_pokemon(pokemon_side, std::move(added));
}

const TrackedPokemon* BattleTracker::apply(BattleSlot slot, const BattlePokemon& pokemon){
    TrackedPokemon* found = find_plate(slot, pokemon);
    if (found == nullptr){
        return nullptr;
    }

    //  The number can be unreadable on the plate of a Pokemon that just fainted. An empty bar isn't enough
    //  to tell that it fainted, because it can have 1 HP left. But it doesn't bring it back either.
    const bool fainted =
        pokemon.status == StatusCondition::FAINTED ||
        (found->fainted && !pokemon.hp && pokemon.hp_ratio == 0);
    if (fainted){
        if (found->active){
            found->leave();
        }
        found->fainted = true;
    }else{
        //  The message that it was sent out is missing.
        if (!found->active){
            send_out(battle_slot_side(slot), *found);
        }
        for (TrackedPokemon& item : side(battle_slot_side(slot)).pokemon){
            //  Only messages make it leave. With Ally Switch, it is in the other slot now.
            if (item.slot == slot){
                item.slot.reset();
            }
        }
        found->slot = slot;
        found->fainted = false;
    }
    found->seen = true;

    //  If the sprite was misread, it says nothing about the form.
    const bool same_species = std::any_of(
        pokemon.candidates.begin(), pokemon.candidates.end(),
        [&](const std::string& slug){ return species_of(slug) == found->species; }
    );
    if (!found->conditions.contains("transformed") && !pokemon.candidates.empty() && same_species){
        const bool mega = std::all_of(pokemon.candidates.begin(), pokemon.candidates.end(), [](const std::string& slug){
            return slug.find("-mega") != std::string::npos;
        });
        const bool known = std::find(
            pokemon.candidates.begin(), pokemon.candidates.end(), found->form
        ) != pokemon.candidates.end();
        //  A Pokemon stays Mega Evolved. If it doesn't look like it, the plate isn't up to date yet.
        if (!known && (mega || !found->mega) && species_of(pokemon.candidates[0]) == found->species){
            found->form = pokemon.slug;
        }
        found->mega |= mega;
    }

    found->status = fainted ? StatusCondition::NONE : pokemon.status;
    found->hp_ratio = fainted ? 0 : pokemon.hp_ratio;
    if (is_own_slot(slot)){
        found->hp = fainted ? 0 : pokemon.hp ? pokemon.hp->current : -1;
        if (pokemon.hp){
            found->max_hp = pokemon.hp->max;
        }
    }else{
        found->hp = -1;     //  It is a percentage. So `hp_ratio` has it already.
    }
    return found;
}

const TrackedPokemon* BattleTracker::apply_if_healed(BattleSlot slot, const BattlePokemon& pokemon){
    //  The bar and the number are rounded.
    constexpr double MIN_HEAL = 0.015;
    const TrackedPokemon* found = find_plate(slot, pokemon);
    if (found == nullptr || !found->active || found->hp_ratio < 0 || pokemon.hp_ratio < found->hp_ratio + MIN_HEAL){
        return nullptr;
    }
    return apply(slot, pokemon);
}

void BattleTracker::set_active_slots(const BattleHud& hud){
    for (BattleSide item : {BattleSide::OWN, BattleSide::OPPONENT}){
        //  If the plates of a side are missing, something else hides them.
        const bool any = std::any_of(ALL_BATTLE_SLOTS.begin(), ALL_BATTLE_SLOTS.end(), [&](BattleSlot slot){
            return battle_slot_side(slot) == item && hud[slot];
        });
        if (!any){
            continue;
        }
        std::vector<TrackedPokemon>& team = side(item).pokemon;
        const bool any_unknown = std::any_of(ALL_BATTLE_SLOTS.begin(), ALL_BATTLE_SLOTS.end(), [&](BattleSlot slot){
            return battle_slot_side(slot) == item && hud[slot] &&
                hud[slot]->status != StatusCondition::FAINTED &&
                std::none_of(team.begin(), team.end(), [&](const TrackedPokemon& pokemon){
                    return pokemon.active && pokemon.slot == slot;
                });
        });
        for (TrackedPokemon& pokemon : team){
            if (pokemon.active && (pokemon.slot ? !hud[*pokemon.slot] : !any_unknown)){
                pokemon.leave();
            }
        }
    }
}


std::string BattleTracker::result_from_faints() const{
    if (m_format == BattleFormat::UNKNOWN){
        return "";
    }
    const std::ptrdiff_t selected = m_format == BattleFormat::SINGLES ? 3 : 4;
    auto lost = [&](BattleSide item){
        const std::vector<TrackedPokemon>& team = side(item).pokemon;
        return std::count_if(team.begin(), team.end(), [](const TrackedPokemon& pokemon){
            return pokemon.fainted;
        }) >= selected;
    };
    const bool own = lost(BattleSide::OWN);
    const bool opponent = lost(BattleSide::OPPONENT);
    //  If both have none left, the game decides.
    return own == opponent ? "" : own ? "loss" : "win";
}

std::string BattleTracker::to_str() const{
    std::string ret;
    auto slug = [&](const auto& effect){
        return effect_to_str(effect.first, effect.second);
    };
    auto title = [&](const auto& effect){
        return effect_to_str(slug_to_title(effect.first), effect.second);
    };
    ret += "Weather: " + (m_weather.empty() ? "none" : StringTools::join(m_weather, ", ", slug));
    ret += " | Terrain: " + (m_terrain.empty() ? "none" : StringTools::join(m_terrain, ", ", slug));
    if (!m_field_effects.empty()){
        ret += " | Field: " + StringTools::join(m_field_effects, ", ", title);
    }
    ret += "\n";

    //  Singles only has one position on each side.
    const bool show_slot = m_format == BattleFormat::DOUBLES;
    for (BattleSide item : {BattleSide::OWN, BattleSide::OPPONENT}){
        const TrackedSide& current = side(item);
        ret += item == BattleSide::OWN ? "Your side" : "Opponent's side";
        if (!current.effects.empty()){
            ret += " (" + StringTools::join(current.effects, ", ", title) + ")";
        }
        ret += ":\n";

        //  The ones on the field first.
        std::vector<const TrackedPokemon*> team;
        for (const TrackedPokemon& pokemon : current.pokemon){
            team.emplace_back(&pokemon);
        }
        std::stable_partition(team.begin(), team.end(), [](const TrackedPokemon* pokemon){
            return pokemon->active;
        });
        for (const TrackedPokemon* pokemon : team){
            ret += std::string(pokemon->active ? "  > " : "    ") + pokemon->to_str(show_slot) + "\n";
        }
    }
    return ret;
}



//  Give messages and plates to a tracker, and compare its state after them.
class Test_BattleTracker : public UnitTest{
public:
    using Run = std::function<void(BattleTracker&)>;

    Test_BattleTracker(
        std::string name,
        BattleFormat format, std::vector<std::string> opponent_team,
        Run run, std::string expected,
        std::string expected_result_from_faints = ""
    )
        : UnitTest("PokemonChampions::BattleTracker - " + std::move(name))
        , m_format(format)
        , m_opponent_team(std::move(opponent_team))
        , m_run(std::move(run))
        , m_expected(std::move(expected))
        , m_expected_result_from_faints(std::move(expected_result_from_faints))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BattleTracker tracker(m_format, m_opponent_team);
        m_run(tracker);
        const std::string received = tracker.to_str();
        if (received != m_expected){
            return "Expected:\n" + m_expected + "Received:\n" + received;
        }
        const std::string result = tracker.result_from_faints();
        if (result != m_expected_result_from_faints){
            return "Expected the result \"" + m_expected_result_from_faints + "\", received \"" + result + "\"";
        }
        return true;
    }

private:
    const BattleFormat m_format;
    const std::vector<std::string> m_opponent_team;
    const Run m_run;
    const std::string m_expected;
    const std::string m_expected_result_from_faints;
};

void add_tests_BattleTracker(UnitTestDatabase& database){
    auto text = [](BattleTracker& tracker, const std::vector<std::string>& messages){
        for (const std::string& message : messages){
            const std::optional<BattleEvent> event = BattleTextParser::instance().parse(Language::English, message);
            if (!event){
                throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Not a battle message: " + message);
            }
            tracker.apply(*event);
        }
    };
    auto popup = [](
        BattleTracker& tracker, BattleSide side, const std::string& line0, const std::string& line1
    ){
        const std::optional<BattleEvent> event = BattleTextParser::instance().parse_popup(
            Language::English, line0, line1, side
        );
        if (!event){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Not a popup: " + line0 + " " + line1);
        }
        tracker.apply(*event);
    };
    auto plate = [](
        BattleTracker& tracker, BattleSlot slot,
        std::vector<std::string> candidates, int hp, int max_hp,
        StatusCondition status = StatusCondition::NONE
    ){
        BattlePokemon pokemon;
        if (candidates.size() == 1){
            pokemon.slug = candidates[0];
        }
        pokemon.candidates = std::move(candidates);
        pokemon.hp = BattleHp{hp, max_hp};
        pokemon.hp_ratio = (double)hp / max_hp;
        pokemon.status = status;
        tracker.apply(slot, pokemon);
    };

    database.add<Test_BattleTracker>(
        "Singles", BattleFormat::SINGLES,
        std::vector<std::string>{"rotom-wash", "garchomp", "charizard"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!", "Go! Blaziken!"});
            plate(tracker, BattleSlot::OWN_LEFT, {"blaziken"}, 155, 155);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 100, 100);
            tracker.start_turn();
            text(tracker, {
                "Blaziken used Swords Dance!", "Blaziken’s Attack rose sharply!",
                "The opposing Garchomp used Stealth Rock!", "Pointed stones float in the air around your side!",
            });
            tracker.start_turn();
            text(tracker, {
                "Alice withdrew Garchomp!", "Alice sent out Charizard!",
                "Blaziken used Protect!",
            });
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"charizard"}, 100, 100);
            tracker.start_turn();
            text(tracker, {
                "The opposing Charizard’s Charizardite Y is reacting to Alice’s Omni Ring!",
                "The opposing Charizard has Mega Evolved into Mega Charizard Y!",
                "The sunlight turned harsh!", "Blaziken was burned!",
            });
            plate(tracker, BattleSlot::OWN_LEFT, {"blaziken"}, 60, 155, StatusCondition::BURN);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"charizard-mega-y"}, 45, 100);
        },
        "Weather: sun | Terrain: none\n"
        "Your side (Stealth Rock):\n"
        "  > Blaziken: 60/155 (39%), burn | Moves: Swords Dance, Protect\n"
        "Opponent's side:\n"
        "  > Mega Charizard Y: 45% | Items: Charizardite Y\n"
        "    Wash Rotom: not seen yet\n"
        "    Garchomp: 100% | Moves: Stealth Rock\n"
    );
    database.add<Test_BattleTracker>(
        "Doubles", BattleFormat::DOUBLES,
        std::vector<std::string>{"garchomp", "incineroar"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp and Incineroar!", "Go! Farigiraf and Azumarill!"});
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"incineroar"}, 100, 100);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 100, 100);
            plate(tracker, BattleSlot::OWN_LEFT, {"farigiraf"}, 219, 219);
            plate(tracker, BattleSlot::OWN_RIGHT, {"azumarill"}, 207, 207);
            tracker.start_turn();
            text(tracker, {
                "Farigiraf used Trick Room!", "Farigiraf twisted the dimensions!",
                "The opposing Garchomp knocked off Azumarill’s Sitrus Berry!",
                "The opposing Incineroar fainted!",
            });
        },
        "Weather: none | Terrain: none | Field: Trick Room\n"
        "Your side:\n"
        "  > Farigiraf (left): 219/219 (100%) | Moves: Trick Room\n"
        "  > Azumarill (right): 207/207 (100%) | Items: Sitrus Berry\n"
        "Opponent's side:\n"
        "  > Garchomp (right): 100%\n"
        "    Incineroar: fainted\n"
    );
    //  The messages don't tell who is on which side. The plates do.
    database.add<Test_BattleTracker>(
        "Doubles: both are replaced", BattleFormat::DOUBLES,
        std::vector<std::string>{"garchomp", "incineroar", "charizard", "sneasler"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp and Incineroar!", "Go! Farigiraf and Azumarill!"});
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"incineroar"}, 100, 100);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 100, 100);
            plate(tracker, BattleSlot::OWN_LEFT, {"farigiraf"}, 219, 219);
            text(tracker, {
                "The opposing Garchomp fainted!", "The opposing Incineroar fainted!",
                "Alice sent out Charizard!", "Alice sent out Sneasler!",
            });
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"sneasler"}, 100, 100);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"charizard"}, 100, 100);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Farigiraf (left): 219/219 (100%)\n"
        "  > Azumarill: 100%\n"
        "Opponent's side:\n"
        "  > Charizard (right): 100%\n"
        "  > Sneasler (left): 100%\n"
        "    Garchomp: fainted\n"
        "    Incineroar: fainted\n"
    );
    //  Nobody leaves the field, so their conditions stay.
    database.add<Test_BattleTracker>(
        "Ally Switch", BattleFormat::DOUBLES, std::vector<std::string>{},
        [=](BattleTracker& tracker){
            text(tracker, {"Go! Farigiraf and Azumarill!"});
            plate(tracker, BattleSlot::OWN_LEFT, {"farigiraf"}, 219, 219);
            plate(tracker, BattleSlot::OWN_RIGHT, {"azumarill"}, 207, 207);
            text(tracker, {
                "Farigiraf became confused!", "Azumarill was seeded!", "Farigiraf used Ally Switch!",
                "Farigiraf and Azumarill switched places!",
            });
            plate(tracker, BattleSlot::OWN_LEFT, {"azumarill"}, 207, 207);
            plate(tracker, BattleSlot::OWN_RIGHT, {"farigiraf"}, 200, 219);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Farigiraf (right): 200/219 (91%), confusion | Moves: Ally Switch\n"
        "  > Azumarill (left): 207/207 (100%), leech-seed\n"
        "Opponent's side:\n"
    );
    //  No message says who left.
    database.add<Test_BattleTracker>(
        "Doubles: dragged out", BattleFormat::DOUBLES, std::vector<std::string>{},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp and Incineroar!"});
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"incineroar"}, 100, 100);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 100, 100);
            text(tracker, {"The opposing Sneasler was dragged out!"});
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"sneasler"}, 100, 100);
            BattleHud hud;
            hud[BattleSlot::OPPONENT_LEFT].emplace();
            hud[BattleSlot::OPPONENT_RIGHT].emplace();
            tracker.set_active_slots(hud);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "Opponent's side:\n"
        "  > Garchomp (right): 100%\n"
        "  > Sneasler (left): 100%\n"
        "    Incineroar: 100%\n"
    );
    using EffectType = FieldEffect::Type;
    database.add<Test_BattleTracker>(
        "Turns of the field effects", BattleFormat::SINGLES,
        std::vector<std::string>{},
        [=](BattleTracker& tracker){
            tracker.start_turn();
            tracker.apply({{EffectType::WEATHER, "rain"}, 1, 5});
            text(tracker, {
                "It started to snow!", "Pointed stones float in the air on the opposing side!",
                "A tailwind started blowing on your side!",
            });
            tracker.start_turn();
            tracker.apply({{EffectType::WEATHER, "snow"}, 4, 5});
            tracker.apply({{EffectType::TERRAIN, "psychic"}, 2, 5});
            tracker.apply({{EffectType::FIELD, "trick-room"}, 3, 5});
            tracker.apply({{EffectType::SIDE, "stealth-rock"}});
            tracker.apply({{EffectType::SIDE, "aurora-veil"}, 7, 8});
            tracker.start_turn();
            //  There is no message when the terrain ends.
            tracker.start_turn();
        },
        "Weather: snow 2/5 | Terrain: none | Field: Trick Room 1/5\n"
        "Your side (Aurora Veil 5/8, Tailwind):\n"
        "Opponent's side (Stealth Rock):\n"
    );
    database.add<Test_BattleTracker>(
        "Misread names", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp", "sneasler"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchornp!", "Go! Blaziker!", "Blaziker used Protect!"});
            plate(tracker, BattleSlot::OWN_LEFT, {"blaziken"}, 155, 155);
            text(tracker, {"Blaziken used Swords Dance!"});
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Blaziken: 155/155 (100%) | Moves: Protect, Swords Dance\n"
        "Opponent's side:\n"
        "  > Garchomp: 100%\n"
        "    Sneasler: not seen yet\n"
    );
    database.add<Test_BattleTracker>(
        "Items and conditions", BattleFormat::SINGLES,
        std::vector<std::string>{},
        [=](BattleTracker& tracker){
            text(tracker, {
                "Alice sent out Garchomp!", "Go! Slowbro!",
                "Slowbro returned its stats to normal using its White Herb!",
                "Slowbro obtained a Choice Scarf.",
                "Spikes were scattered on the ground all around your side!",
                "Spikes were scattered on the ground all around your side!",
                "Slowbro became confused!", "The opposing Garchomp became confused!",
                "The opposing Garchomp snapped out of its confusion!",
            });
        },
        "Weather: none | Terrain: none\n"
        "Your side (Spikes):\n"
        "  > Slowbro: 100%, confusion | Items: White Herb, Choice Scarf\n"
        "Opponent's side:\n"
        "  > Garchomp: 100%\n"
    );
    database.add<Test_BattleTracker>(
        "Popups", BattleFormat::DOUBLES,
        std::vector<std::string>{"garchomp", "incineroar"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp and Incineroar!", "Go! Farigiraf and Garchomp!"});
            popup(tracker, BattleSide::OPPONENT, "Incineroar’s", "Intimidate");
            popup(tracker, BattleSide::OPPONENT, "Garchomp’s", "Rocky Helmet");
            popup(tracker, BattleSide::OWN, "Garchomp’s", "Rough Skin");
            popup(tracker, BattleSide::OWN, "Farigiraf’s", "Sitrus Berry");
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"incineroar"}, 100, 100);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Farigiraf: 100% | Items: Sitrus Berry\n"
        "  > Garchomp: 100% | Abilities: Rough Skin\n"
        "Opponent's side:\n"
        "  > Garchomp: 100% | Items: Rocky Helmet\n"
        "  > Incineroar (left): 100% | Abilities: Intimidate\n"
    );
    database.add<Test_BattleTracker>(
        "Switches without messages", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp", "sneasler"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!", "Go! Espeon!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 50, 100, StatusCondition::POISON);
            text(tracker, {"Go! Vaporeon!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"sneasler"}, 100, 100);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Vaporeon: 100%\n"
        "    Espeon: 100%\n"
        "Opponent's side:\n"
        "  > Sneasler: 100%\n"
        "    Garchomp: 50%, poison\n"
    );
    //  The plate is still there for a moment, with an empty bar and a number that can't be read.
    database.add<Test_BattleTracker>(
        "Plate of a fainted Pokemon", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!", "Go! Espeon!"});
            BattlePokemon empty_bar;
            empty_bar.candidates = {"espeon"};
            tracker.apply(BattleSlot::OWN_LEFT, empty_bar);     //  It may have 1 HP left.
            text(tracker, {"The opposing Garchomp fainted!"});
            empty_bar.candidates = {"garchomp"};
            tracker.apply(BattleSlot::OPPONENT_RIGHT, empty_bar);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Espeon: 0%\n"
        "Opponent's side:\n"
        "    Garchomp: fainted\n"
    );
    database.add<Test_BattleTracker>(
        "Every Pokemon fainted", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp"},
        [=](BattleTracker& tracker){
            text(tracker, {
                "Alice sent out Garchomp!", "Go! Espeon!", "Espeon fainted!",
                "Go! Umbreon!", "Umbreon fainted!", "Go! Vaporeon!", "Vaporeon fainted!",
            });
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "    Espeon: fainted\n"
        "    Umbreon: fainted\n"
        "    Vaporeon: fainted\n"
        "Opponent's side:\n"
        "  > Garchomp: 100%\n",
        "loss"
    );
    //  The whole team is known, so there can't be a Gabite or a Mega Gengar.
    const std::vector<std::string> FULL_TEAM{
        "garchomp", "incineroar", "charizard", "rotom-wash", "sneasler", "primarina",
    };
    database.add<Test_BattleTracker>(
        "Misread sprite", BattleFormat::SINGLES, FULL_TEAM,
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 100, 100);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"gabite"}, 60, 100);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"gengar-mega"}, 50, 100);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "Opponent's side:\n"
        "  > Garchomp: 50%\n"
        "    Incineroar: not seen yet\n"
        "    Charizard: not seen yet\n"
        "    Wash Rotom: not seen yet\n"
        "    Sneasler: not seen yet\n"
        "    Primarina: not seen yet\n"
    );
    database.add<Test_BattleTracker>(
        "Name that isn't in the team", BattleFormat::SINGLES, FULL_TEAM,
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!", "The opposing Gabite used Protect!"});
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "Opponent's side:\n"
        "  > Garchomp: 100%\n"
        "    Incineroar: not seen yet\n"
        "    Charizard: not seen yet\n"
        "    Wash Rotom: not seen yet\n"
        "    Sneasler: not seen yet\n"
        "    Primarina: not seen yet\n"
    );

    //  This doesn't tell which Ability it has now. That is for the programs that read the log.
    database.add<Test_BattleTracker>(
        "Every Ability that was shown", BattleFormat::SINGLES,
        std::vector<std::string>{"tatsugiri-curly"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Tatsugiri!", "Go! Staraptor!"});
            popup(tracker, BattleSide::OWN, "Staraptor’s", "Intimidate");
            text(tracker, {
                "Staraptor has Mega Evolved into Mega Staraptor!",
                "The opposing Tatsugiri has Mega Evolved into Mega Tatsugiri!",
                "Staraptor’s Ability became Mummy!",
            });
            popup(tracker, BattleSide::OPPONENT, "Tatsugiri’s", "Special Order");
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Mega Staraptor: 100% | Abilities: Intimidate, Mummy\n"
        "Opponent's side:\n"
        "  > Mega Tatsugiri Curly Form: 100% | Abilities: Special Order\n"
    );
    database.add<Test_BattleTracker>(
        "Transform", BattleFormat::SINGLES,
        std::vector<std::string>{"ditto", "garchomp"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Ditto!", "Go! Staraptor!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"ditto"}, 100, 100);
            text(tracker, {"The opposing Ditto transformed into Staraptor!", "The opposing Ditto used Close Combat!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"staraptor"}, 70, 100);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Staraptor: 100%\n"
        "Opponent's side:\n"
        "  > Ditto: 70%, transformed | Moves: Close Combat\n"
        "    Garchomp: not seen yet\n"
    );
}


}
}
}
