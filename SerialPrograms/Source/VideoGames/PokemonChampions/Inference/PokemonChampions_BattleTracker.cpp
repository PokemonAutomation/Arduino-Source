/*  Battle Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonTools/OCR/OCR_StringNormalization.h"
#include "CommonTools/OCR/OCR_TextMatcher.h"
#include "Pokemon/Resources/Pokemon_PokemonForms.h"
#include "PokemonChampions_BattleTracker.h"
#include "PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

namespace{

using NameType = BattleEventName::Type;

constexpr int MAX_STAT_STAGE = 6;

//  How much of a nickname can be misread.
constexpr double MAX_NICKNAME_ERROR = 0.34;


std::string species_of(const std::string& form_slug){
    const Pokemon::PokemonForm* form = Pokemon::get_pokemon_form(form_slug);
    return form == nullptr ? form_slug : form->species();
}

//  e.g. "dragon-claw" -> "Dragon Claw"
std::string slug_to_title(const std::string& slug){
    std::string ret = slug;
    bool start = true;
    for (char& ch : ret){
        if (ch == '-'){
            ch = ' ';
        }else if (start && ch >= 'a' && ch <= 'z'){
            ch += 'A' - 'a';
        }
        start = ch == ' ';
    }
    return ret;
}

template <typename Container, typename Function>
std::string join(const Container& items, Function&& to_str){
    std::string ret;
    for (const auto& item : items){
        if (!ret.empty()){
            ret += ", ";
        }
        ret += to_str(item);
    }
    return ret;
}

//  0 if they are the same, 1 if nothing is.
double nickname_error(const std::string& x, const std::string& y){
    const std::u32string a = OCR::normalize_utf32(x);
    const std::u32string b = OCR::normalize_utf32(y);
    const size_t length = std::max(a.size(), b.size());
    if (length == 0){
        //  There is nothing left of a name that only has symbols.
        return x == y ? 0 : 1;
    }
    return (double)OCR::levenshtein_distance(a, b) / length;
}

BattleSide other_side(BattleSide side){
    return side == BattleSide::OWN ? BattleSide::OPPONENT : BattleSide::OWN;
}

BattleSide slot_side(BattleSlot slot){
    return is_own_slot(slot) ? BattleSide::OWN : BattleSide::OPPONENT;
}

StatusCondition parse_status(const std::string& slug){
    for (StatusCondition status : {
        StatusCondition::PARALYSIS, StatusCondition::FREEZE, StatusCondition::BURN,
        StatusCondition::POISON, StatusCondition::BAD_POISON, StatusCondition::SLEEP,
    }){
        if (status_condition_slug(status) == slug){
            return status;
        }
    }
    return StatusCondition::NONE;
}

//  These stay after the game says that they did something. The other items are used up.
bool is_item_kept(const std::string& item){
    static const std::set<std::string> KEPT{
        "air-balloon", "bright-powder", "flame-orb", "focus-band", "leftovers", "life-orb", "quick-claw",
        "rocky-helmet", "shell-bell", "toxic-orb",
    };
    return KEPT.contains(item);
}

//  These use another move, that the Pokemon doesn't have to know.
bool is_calling_move(const std::string& move){
    static const std::set<std::string> CALLING{
        "assist", "copycat", "me-first", "metronome", "mirror-move", "nature-power",
    };
    return CALLING.contains(move);
}

int max_layers(const std::string& effect){
    return effect == "spikes" ? 3 : effect == "toxic-spikes" ? 2 : 1;
}

void change_stage(TrackedPokemon& pokemon, const std::string& stat, int stage){
    stage = std::clamp(stage, -MAX_STAT_STAGE, MAX_STAT_STAGE);
    if (stage == 0){
        pokemon.stat_stages.erase(stat);
    }else{
        pokemon.stat_stages[stat] = stage;
    }
}
int stat_stage(const TrackedPokemon& pokemon, const std::string& stat){
    const auto iter = pokemon.stat_stages.find(stat);
    return iter == pokemon.stat_stages.end() ? 0 : iter->second;
}

}



std::string TrackedPokemon::display_name() const{
    if (species.empty()){
        return "\"" + nickname + "\"";
    }
    std::string ret = champions_form_display_name(form.empty() ? species : form);
    if (mega && !ret.starts_with("Mega ")){
        ret = "Mega " + ret;
    }
    if (!nickname.empty()){
        ret += " (\"" + nickname + "\")";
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

std::string TrackedPokemon::to_str() const{
    std::string ret = display_name() + ": ";
    if (!seen){
        return ret + "not seen yet";
    }
    ret += fainted ? "fainted" : hp_to_str();
    if (!fainted && status != StatusCondition::NONE){
        ret += ", " + status_condition_slug(status);
    }
    if (!stat_stages.empty()){
        ret += ", " + join(stat_stages, [](const auto& item){
            return std::format("{:+} {}", item.second, item.first);
        });
    }
    if (!conditions.empty()){
        ret += ", " + join(conditions, [](const std::string& item){ return item; });
    }
    if (!moves.empty()){
        ret += " | Moves: " + join(moves, slug_to_title);
    }
    if (!item.empty()){
        ret += " | Item: " + slug_to_title(item) + (item_lost ? " (gone)" : "");
    }
    if (!ability.empty()){
        ret += " | Ability: " + slug_to_title(ability);
    }
    return ret;
}

void TrackedPokemon::leave(){
    active = false;
    slot.reset();
    stat_stages.clear();
    conditions.clear();
    last_move.clear();
}



BattleTracker::BattleTracker(BattleFormat format, const std::vector<std::string>& opponent_team)
    : m_format(format)
{
    for (const std::string& slug : opponent_team){
        TrackedPokemon pokemon;
        pokemon.species = species_of(slug);
        pokemon.form = slug;
        side(BattleSide::OPPONENT).pokemon.emplace_back(std::move(pokemon));
    }
}


TrackedPokemon* BattleTracker::find_species(BattleSide pokemon_side, const std::string& species){
    for (TrackedPokemon& pokemon : side(pokemon_side).pokemon){
        if (pokemon.species == species){
            return &pokemon;
        }
    }
    return nullptr;
}

TrackedPokemon* BattleTracker::find_nickname(BattleSide pokemon_side, const std::string& nickname){
    TrackedPokemon* best = nullptr;
    double best_error = MAX_NICKNAME_ERROR;
    for (TrackedPokemon& pokemon : side(pokemon_side).pokemon){
        if (pokemon.nickname.empty()){
            continue;
        }
        const double error = nickname_error(pokemon.nickname, nickname);
        if (error < best_error){
            best = &pokemon;
            best_error = error;
        }
    }
    return best;
}

TrackedPokemon* BattleTracker::find(const BattleEventName* name, bool sent_out){
    if (name == nullptr || name->side == BattleSide::NONE){
        return nullptr;
    }
    TrackedPokemon* same_species = name->slug.empty() ? nullptr : find_species(name->side, name->slug);
    if (same_species != nullptr && same_species->nickname.empty()){
        return same_species;
    }
    //  The nickname of a Pokemon can be the name of another species.
    if (TrackedPokemon* pokemon = find_nickname(name->side, name->text)){
        return pokemon;
    }
    if (same_species != nullptr){
        return same_species;
    }
    if (!name->exact && !sent_out){
        //  This is the first message about a Pokemon that this only knows from its plate.
        TrackedPokemon* active = singles_active(name->side);
        if (active != nullptr && active->nickname.empty()){
            active->nickname = name->text;
            return active;
        }
    }

    TrackedPokemon pokemon;
    if (!name->exact){
        pokemon.nickname = name->text;
        pokemon.species_guess = name->slug;
    }else{
        pokemon.species = name->slug;
    }
    std::vector<TrackedPokemon>& team = side(name->side).pokemon;
    team.emplace_back(std::move(pokemon));
    return &team.back();
}

TrackedPokemon* BattleTracker::singles_active(BattleSide pokemon_side){
    if (m_format != BattleFormat::SINGLES){
        return nullptr;
    }
    for (TrackedPokemon& pokemon : side(pokemon_side).pokemon){
        if (pokemon.active){
            return &pokemon;
        }
    }
    return nullptr;
}


void BattleTracker::send_out(BattleSide pokemon_side, TrackedPokemon& pokemon){
    std::map<std::string, int> passed_stages;
    bool passed_substitute = false;

    //  In Doubles, the messages say who leaves, except for these moves.
    for (TrackedPokemon& item : side(pokemon_side).pokemon){
        if (&item == &pokemon || !item.active){
            continue;
        }
        const bool baton_pass = item.last_move == "baton-pass";
        const bool shed_tail = item.last_move == "shed-tail";
        if (baton_pass){
            passed_stages = item.stat_stages;
        }
        if (baton_pass || shed_tail){
            passed_substitute = item.conditions.contains("substitute");
        }
        if (baton_pass || shed_tail || m_format == BattleFormat::SINGLES){
            item.leave();
        }
    }

    pokemon.leave();
    pokemon.seen = true;
    pokemon.active = true;
    pokemon.fainted = false;
    pokemon.stat_stages = std::move(passed_stages);
    if (passed_substitute){
        pokemon.conditions.insert("substitute");
    }
}


size_t BattleTracker::start_turn(){
    //  These only last for the turn that they are used on.
    for (TrackedSide& item : m_sides){
        item.effects.erase("wide-guard");
        item.effects.erase("quick-guard");
    }
    return ++m_turn;
}

void BattleTracker::apply(const BattleEvent& event){
    switch (event.type){
    case BattleEventType::WEATHER_STARTED:
        m_weather = event.value;
        return;
    case BattleEventType::WEATHER_ENDED:
        m_weather.clear();
        return;
    case BattleEventType::TERRAIN_STARTED:
        m_terrain = event.value;
        return;
    case BattleEventType::TERRAIN_ENDED:
        m_terrain.clear();
        return;
    case BattleEventType::FIELD_STARTED:
        m_field_effects.insert(event.value);
        return;
    case BattleEventType::FIELD_ENDED:
        m_field_effects.erase(event.value);
        return;

    case BattleEventType::SIDE_STARTED:
        if (event.side != BattleSide::NONE){
            int& layers = side(event.side).effects[event.value];
            layers = std::min(layers + 1, max_layers(event.value));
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

    case BattleEventType::STAT_CHANGED:
    case BattleEventType::STAT_LIMIT:
    case BattleEventType::STATS_RESET:
    case BattleEventType::STATS_INVERTED:
    case BattleEventType::STATS_SWAPPED:
    case BattleEventType::STATS_COPIED:
        apply_stats(event);
        apply_item(event);
        return;

    case BattleEventType::BATTLE_ENDED:
        m_result = event.value;
        return;

    case BattleEventType::SENT_OUT:
    case BattleEventType::DRAGGED_OUT:
        //  There are two in Doubles, at the start of the battle.
        for (size_t c = 0; const BattleEventName* name = event.name(NameType::POKEMON, c); c++){
            if (TrackedPokemon* pokemon = find(name, true)){
                send_out(name->side, *pokemon);
            }
        }
        return;

    case BattleEventType::POSITIONS_SWAPPED:{
        TrackedPokemon* first = find(event.name(NameType::POKEMON, 0));
        //  The first one can move while this adds the second one.
        const std::optional<BattleSlot> slot = first == nullptr ? std::nullopt : first->slot;
        TrackedPokemon* second = find(event.name(NameType::POKEMON, 1));
        first = find(event.name(NameType::POKEMON, 0));
        if (first != nullptr && second != nullptr){
            first->slot = second->slot;
            second->slot = slot;
        }
        return;
    }

    case BattleEventType::CONDITION_STARTED:
        if (event.pokemon() == nullptr){
            //  Perish Song
            for (TrackedSide& item : m_sides){
                for (TrackedPokemon& pokemon : item.pokemon){
                    if (pokemon.active){
                        pokemon.conditions.insert(event.value);
                    }
                }
            }
            return;
        }
        if (event.value == "curse"){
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
        if (move == nullptr || move->slug.empty()){
            return;
        }
        const bool own_move =
            !is_calling_move(pokemon.last_move) &&
            !pokemon.conditions.contains("transformed") &&
            move->slug != "struggle";
        if (own_move && std::find(pokemon.moves.begin(), pokemon.moves.end(), move->slug) == pokemon.moves.end()){
            pokemon.moves.emplace_back(move->slug);
        }
        pokemon.last_move = move->slug;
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
        pokemon.hp_ratio = 0.5;
        pokemon.hp = pokemon.max_hp > 0 ? pokemon.max_hp / 2 : -1;
        return;
    case BattleEventType::WITHDREW:
        pokemon.leave();
        return;

    case BattleEventType::MEGA_EVOLVED:{
        pokemon.mega = true;
        const BattleEventName* mega = event.name(NameType::MEGA);
        for (const std::string& form : {mega == nullptr ? "" : mega->slug, pokemon.species + "-mega"}){
            if (form.find("-mega") != std::string::npos && Pokemon::get_pokemon_form(form) != nullptr){
                pokemon.form = form;
                break;
            }
        }
        return;
    }

    case BattleEventType::STATUS_INFLICTED:
        pokemon.status = parse_status(event.value);
        pokemon.conditions.erase("drowsy");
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
        const std::string slug = ability == nullptr ? event.value : ability->slug;
        if (slug.empty()){
            return;
        }
        pokemon.ability = slug;
        //  "X copied Y's Ability!"
        if (ability != nullptr){
            if (TrackedPokemon* other = find(event.name(NameType::POKEMON, 1))){
                other->ability = slug;
            }
        }
        return;
    }

    default:
        return;
    }
}

void BattleTracker::apply_item(const BattleEvent& event){
    const BattleEventName* first_name = event.name(NameType::POKEMON, 0);
    if (first_name == nullptr){
        return;
    }

    if (event.type == BattleEventType::ITEMS_SWAPPED){
        for (TrackedPokemon* pokemon : {find(first_name), singles_active(other_side(first_name->side))}){
            if (pokemon != nullptr){
                pokemon->item.clear();
                pokemon->item_lost = false;
            }
        }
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

    auto set_item = [&](TrackedPokemon* pokemon, bool lost){
        if (pokemon != nullptr){
            pokemon->item = item;
            pokemon->item_lost = lost;
        }
    };
    const BattleEventName* second_name = event.name(NameType::POKEMON, 1);

    switch (event.type){
    case BattleEventType::ITEM_REVEALED:
        set_item(find(second_name == nullptr ? first_name : second_name), false);
        return;
    case BattleEventType::ITEM_GAINED:
        set_item(find(first_name), false);
        return;
    case BattleEventType::ITEM_LOST:
        if (event.value == "eaten"){
            set_item(singles_active(other_side(first_name->side)), true);
        }else if (event.value == "given"){
            set_item(find(first_name), true);
            set_item(find(second_name), false);
        }else{
            set_item(find(second_name == nullptr ? first_name : second_name), true);
            if (event.value == "stolen"){
                set_item(find(first_name), false);
            }
        }
        return;
    default:
        //  Used, or it did something else like curing a status condition. Mega Stones are kept.
        set_item(find(first_name), event.type != BattleEventType::MEGA_EVOLUTION_STARTED && !is_item_kept(item));
        return;
    }
}

void BattleTracker::apply_stats(const BattleEvent& event){
    const BattleEventName* name = event.pokemon();
    if (name == nullptr){
        if (event.type == BattleEventType::STATS_RESET){
            for (TrackedSide& item : m_sides){
                for (TrackedPokemon& pokemon : item.pokemon){
                    pokemon.stat_stages.clear();
                }
            }
        }
        return;
    }

    switch (event.type){
    case BattleEventType::STAT_CHANGED:
    case BattleEventType::STAT_LIMIT:
        //  One message can be about two Pokemon and many stats.
        for (size_t c = 0; const BattleEventName* item = event.name(NameType::POKEMON, c); c++){
            TrackedPokemon* pokemon = find(item);
            if (pokemon == nullptr){
                continue;
            }
            if (event.value == "max-attack"){
                change_stage(*pokemon, "attack", MAX_STAT_STAGE);
            }
            for (size_t s = 0; const BattleEventName* stat = event.name(NameType::STAT, s); s++){
                if (stat->slug.empty()){
                    continue;
                }
                if (event.value == "max"){
                    change_stage(*pokemon, stat->slug, MAX_STAT_STAGE);
                }else if (event.value == "min"){
                    change_stage(*pokemon, stat->slug, -MAX_STAT_STAGE);
                }else if (event.value.size() == 2){
                    const int change = event.value[1] - '0';
                    change_stage(
                        *pokemon, stat->slug,
                        stat_stage(*pokemon, stat->slug) + (event.value[0] == '-' ? -change : change)
                    );
                }
            }
        }
        return;

    case BattleEventType::STATS_RESET:
        if (TrackedPokemon* pokemon = find(name)){
            std::erase_if(pokemon->stat_stages, [&](const auto& item){
                return event.value != "lowered" || item.second < 0;
            });
        }
        return;
    case BattleEventType::STATS_INVERTED:
        if (TrackedPokemon* pokemon = find(name)){
            for (auto& item : pokemon->stat_stages){
                item.second = -item.second;
            }
        }
        return;

    case BattleEventType::STATS_SWAPPED:{
        //  In Doubles, the message doesn't tell who the target is.
        TrackedPokemon* pokemon = find(name);
        TrackedPokemon* target = singles_active(other_side(name->side));
        if (pokemon == nullptr || target == nullptr){
            return;
        }
        for (const std::string& stat : {event.value, std::string(event.value == "attack" ? "sp-atk" : "sp-def")}){
            const int stage = stat_stage(*pokemon, stat);
            change_stage(*pokemon, stat, stat_stage(*target, stat));
            change_stage(*target, stat, stage);
        }
        return;
    }

    case BattleEventType::STATS_COPIED:{
        TrackedPokemon* pokemon = find(name);
        if (pokemon == nullptr){
            return;
        }
        //  The game doesn't say which side the second Pokemon is on.
        const TrackedPokemon* source = nullptr;
        if (const BattleEventName* source_name = event.name(NameType::POKEMON, 1)){
            for (BattleSide item : {name->side, other_side(name->side)}){
                TrackedPokemon* found = find_nickname(item, source_name->text);
                if (found == nullptr && !source_name->slug.empty()){
                    found = find_species(item, source_name->slug);
                }
                if (found != nullptr && found != pokemon && found->active){
                    source = found;
                }
            }
        }else{
            for (const TrackedPokemon& item : side(name->side).pokemon){
                if (item.active && &item != pokemon){
                    source = &item;
                }
            }
        }
        if (source != nullptr){
            pokemon->stat_stages = source->stat_stages;
        }
        return;
    }

    default:
        return;
    }
}


bool BattleTracker::needs_name(BattleSide pokemon_side) const{
    const std::vector<TrackedPokemon>& team = side(pokemon_side).pokemon;
    return std::any_of(team.begin(), team.end(), [](const TrackedPokemon& pokemon){
        return pokemon.species.empty();
    });
}

TrackedPokemon* BattleTracker::find_plate(
    BattleSlot slot, const BattlePokemon& pokemon, const std::string& name
){
    const BattleSide pokemon_side = slot_side(slot);
    std::vector<TrackedPokemon>& team = side(pokemon_side).pokemon;

    //  What is there already, or could be.
    TrackedPokemon* occupant = nullptr;
    std::vector<TrackedPokemon*> without_slot;
    for (TrackedPokemon& item : team){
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
    if (species.size() > 1){
        //  Only keep the ones that are in the team.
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

    //  Is this a Pokemon that only has a nickname so far?
    TrackedPokemon* found = find_species(pokemon_side, *species.begin());
    size_t unknown = team.size();
    double best_error = MAX_NICKNAME_ERROR;
    for (size_t c = 0; c < team.size(); c++){
        if (!team[c].species.empty()){
            continue;
        }
        const double error = nickname_error(team[c].nickname, name);
        if (error < best_error){
            unknown = c;
            best_error = error;
        }
    }
    if (unknown == team.size() && (found == nullptr || !found->seen)){
        //  In Singles, it is enough that it is the one that was sent out.
        const TrackedPokemon* active = singles_active(pokemon_side);
        if (active != nullptr && active->species.empty()){
            unknown = active - team.data();
        }
    }

    if (unknown < team.size()){
        if (found == nullptr){
            team[unknown].species = *species.begin();
            set_nickname(team[unknown], team[unknown]);
            return &team[unknown];
        }
        merge(*found, team[unknown]);
        team.erase(team.begin() + unknown);
        found = find_species(pokemon_side, *species.begin());
    }
    if (found == nullptr){
        TrackedPokemon added;
        added.species = *species.begin();
        team.emplace_back(std::move(added));
        found = &team.back();
    }
    return found;
}

void BattleTracker::set_nickname(TrackedPokemon& pokemon, const TrackedPokemon& unknown){
    pokemon.nickname = unknown.species_guess == pokemon.species ? "" : unknown.nickname;
}

void BattleTracker::merge(TrackedPokemon& pokemon, const TrackedPokemon& unknown){
    set_nickname(pokemon, unknown);
    pokemon.seen |= unknown.seen;
    pokemon.fainted |= unknown.fainted;
    if (unknown.active){
        pokemon.active = true;
        pokemon.slot = unknown.slot;
    }
    if (pokemon.hp_ratio < 0){
        pokemon.hp_ratio = unknown.hp_ratio;
        pokemon.hp = unknown.hp;
        pokemon.max_hp = unknown.max_hp;
    }
    if (unknown.status != StatusCondition::NONE){
        pokemon.status = unknown.status;
    }
    pokemon.mega |= unknown.mega;
    for (const auto& item : unknown.stat_stages){
        change_stage(pokemon, item.first, stat_stage(pokemon, item.first) + item.second);
    }
    pokemon.conditions.insert(unknown.conditions.begin(), unknown.conditions.end());
    for (const std::string& move : unknown.moves){
        if (std::find(pokemon.moves.begin(), pokemon.moves.end(), move) == pokemon.moves.end()){
            pokemon.moves.emplace_back(move);
        }
    }
    if (!unknown.item.empty()){
        pokemon.item = unknown.item;
        pokemon.item_lost = unknown.item_lost;
    }
    if (!unknown.ability.empty()){
        pokemon.ability = unknown.ability;
    }
    if (!unknown.last_move.empty()){
        pokemon.last_move = unknown.last_move;
    }
}

const TrackedPokemon* BattleTracker::apply(BattleSlot slot, const BattlePokemon& pokemon, const std::string& name){
    TrackedPokemon* found = find_plate(slot, pokemon, name);
    if (found == nullptr){
        return nullptr;
    }

    const bool fainted = pokemon.status == StatusCondition::FAINTED;
    if (fainted){
        if (found->active){
            found->leave();
        }
        found->fainted = true;
    }else{
        //  The message that it was sent out is missing.
        if (!found->active){
            send_out(slot_side(slot), *found);
        }
        for (TrackedPokemon& item : side(slot_side(slot)).pokemon){
            if (&item != found && item.active && item.slot == slot){
                item.leave();
            }
        }
        found->slot = slot;
        found->fainted = false;
    }
    found->seen = true;

    if (!found->conditions.contains("transformed") && !pokemon.candidates.empty()){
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
    found->hp = fainted ? 0 : pokemon.hp;
    if (is_own_slot(slot) && pokemon.max_hp > 0){
        found->max_hp = pokemon.max_hp;
    }
    if (!is_own_slot(slot)){
        found->hp = -1;     //  It is a percentage. So `hp_ratio` has it already.
    }
    return found;
}

void BattleTracker::set_active_slots(const BattleHud& hud){
    for (BattleSide item : {BattleSide::OWN, BattleSide::OPPONENT}){
        //  If the plates of a side are missing, something else hides them.
        const bool any = std::any_of(ALL_BATTLE_SLOTS.begin(), ALL_BATTLE_SLOTS.end(), [&](BattleSlot slot){
            return slot_side(slot) == item && hud[slot];
        });
        if (!any){
            continue;
        }
        std::vector<TrackedPokemon>& team = side(item).pokemon;
        const bool any_unknown = std::any_of(ALL_BATTLE_SLOTS.begin(), ALL_BATTLE_SLOTS.end(), [&](BattleSlot slot){
            return slot_side(slot) == item && hud[slot] &&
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
    ret += "Weather: " + (m_weather.empty() ? "none" : m_weather);
    ret += " | Terrain: " + (m_terrain.empty() ? "none" : m_terrain);
    if (!m_field_effects.empty()){
        ret += " | Field: " + join(m_field_effects, slug_to_title);
    }
    ret += "\n";

    for (BattleSide item : {BattleSide::OWN, BattleSide::OPPONENT}){
        const TrackedSide& current = side(item);
        ret += item == BattleSide::OWN ? "Your side" : "Opponent's side";
        if (!current.effects.empty()){
            ret += " (" + join(current.effects, [](const auto& effect){
                return slug_to_title(effect.first) + (effect.second > 1 ? std::format(" x{}", effect.second) : "");
            }) + ")";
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
            ret += std::string(pokemon->active ? "  > " : "    ") + pokemon->to_str() + "\n";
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
        Run run, std::string expected
    )
        : UnitTest("PokemonChampions::BattleTracker - " + std::move(name))
        , m_format(format)
        , m_opponent_team(std::move(opponent_team))
        , m_run(std::move(run))
        , m_expected(std::move(expected))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BattleTracker tracker(m_format, m_opponent_team);
        m_run(tracker);
        const std::string received = tracker.to_str();
        if (received != m_expected){
            return "Expected:\n" + m_expected + "Received:\n" + received;
        }
        return true;
    }

private:
    const BattleFormat m_format;
    const std::vector<std::string> m_opponent_team;
    const Run m_run;
    const std::string m_expected;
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
        StatusCondition status = StatusCondition::NONE, const std::string& name = ""
    ){
        BattlePokemon pokemon;
        if (candidates.size() == 1){
            pokemon.slug = candidates[0];
        }
        pokemon.candidates = std::move(candidates);
        pokemon.hp = hp;
        pokemon.max_hp = max_hp;
        pokemon.hp_ratio = (double)hp / max_hp;
        pokemon.status = status;
        tracker.apply(slot, pokemon, name);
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
        "  > Blaziken: 60/155 (39%), burn, +2 attack | Moves: Swords Dance, Protect\n"
        "Opponent's side:\n"
        "  > Mega Charizard Y: 45% | Item: Charizardite Y\n"
        "    Wash Rotom: not seen yet\n"
        "    Garchomp: 100% | Moves: Stealth Rock\n"
    );
    database.add<Test_BattleTracker>(
        "Doubles with nicknames", BattleFormat::DOUBLES,
        std::vector<std::string>{"garchomp", "incineroar"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Sharky and Kitty!", "Go! Farigiraf and Bubbles!"});
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"incineroar"}, 100, 100, StatusCondition::NONE, "Kitty");
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 100, 100, StatusCondition::NONE, "Sharkv");
            plate(tracker, BattleSlot::OWN_LEFT, {"farigiraf"}, 219, 219);
            plate(tracker, BattleSlot::OWN_RIGHT, {"azumarill"}, 207, 207, StatusCondition::NONE, "Bubbles");
            tracker.start_turn();
            text(tracker, {
                "Farigiraf used Trick Room!", "Farigiraf twisted the dimensions!",
                "The opposing Sharky knocked off Bubbles’s Sitrus Berry!",
                "The opposing Kitty fainted!",
            });
        },
        "Weather: none | Terrain: none | Field: Trick Room\n"
        "Your side:\n"
        "  > Farigiraf: 219/219 (100%) | Moves: Trick Room\n"
        "  > Azumarill (\"Bubbles\"): 207/207 (100%) | Item: Sitrus Berry (gone)\n"
        "Opponent's side:\n"
        "  > Garchomp (\"Sharky\"): 100%\n"
        "    Incineroar (\"Kitty\"): fainted\n"
    );
    database.add<Test_BattleTracker>(
        "Misread names", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp", "sneasler"},
        [=](BattleTracker& tracker){
            //  "Garchornp" is in the opponent's team. For yours, the plate tells.
            text(tracker, {"Alice sent out Garchornp!", "Go! Blaziker!", "Blaziker used Protect!"});
            plate(tracker, BattleSlot::OWN_LEFT, {"blaziken"}, 155, 155, StatusCondition::NONE, "Blaziken");
            text(tracker, {"Blaziken used Swords Dance!"});
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Blaziken: 155/155 (100%) | Moves: Protect, Swords Dance\n"
        "Opponent's side:\n"
        "  > Garchomp: HP unknown\n"
        "    Sneasler: not seen yet\n"
    );
    database.add<Test_BattleTracker>(
        "Started during the battle", BattleFormat::SINGLES,
        std::vector<std::string>{},
        [=](BattleTracker& tracker){
            plate(tracker, BattleSlot::OWN_LEFT, {"blaziken"}, 155, 155);
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 80, 100);
            text(tracker, {"Rex used Protect!", "The opposing Sneasler used Fake Out!"});
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Blaziken (\"Rex\"): 155/155 (100%) | Moves: Protect\n"
        "Opponent's side:\n"
        "  > Sneasler: HP unknown | Moves: Fake Out\n"
        "    Garchomp: 80%\n"
    );
    database.add<Test_BattleTracker>(
        "Stats, items and conditions", BattleFormat::SINGLES,
        std::vector<std::string>{},
        [=](BattleTracker& tracker){
            text(tracker, {
                "Alice sent out Garchomp!", "Go! Slowbro!",
                "Slowbro’s Attack fell!", "Slowbro’s Sp. Atk rose sharply!",
                "Slowbro returned its stats to normal using its White Herb!",
                "Slowbro switched items with its target!",
                "Slowbro obtained a Choice Scarf.",
                "The opposing Garchomp’s Defense harshly fell!",
                "Slowbro switched all changes to its Attack and Sp. Atk with its target!",
                "Spikes were scattered on the ground all around your side!",
                "Spikes were scattered on the ground all around your side!",
                "Slowbro became confused!", "The opposing Garchomp became confused!",
                "The opposing Garchomp snapped out of its confusion!",
            });
        },
        "Weather: none | Terrain: none\n"
        "Your side (Spikes x2):\n"
        "  > Slowbro: HP unknown, confusion | Item: Choice Scarf\n"
        "Opponent's side:\n"
        "  > Garchomp: HP unknown, -2 defense, +2 sp-atk\n"
    );
    database.add<Test_BattleTracker>(
        "Popups", BattleFormat::DOUBLES,
        std::vector<std::string>{"garchomp", "incineroar"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp and Kitty!", "Go! Farigiraf and Garchomp!"});
            popup(tracker, BattleSide::OPPONENT, "Kitty’s", "Intimidate");
            popup(tracker, BattleSide::OPPONENT, "Garchomp’s", "Rocky Helmet");
            popup(tracker, BattleSide::OWN, "Garchomp’s", "Rough Skin");
            popup(tracker, BattleSide::OWN, "Farigiraf’s", "Sitrus Berry");
            plate(tracker, BattleSlot::OPPONENT_LEFT, {"incineroar"}, 100, 100, StatusCondition::NONE, "Kitty");
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Farigiraf: HP unknown | Item: Sitrus Berry (gone)\n"
        "  > Garchomp: HP unknown | Ability: Rough Skin\n"
        "Opponent's side:\n"
        "  > Garchomp: HP unknown | Item: Rocky Helmet\n"
        "  > Incineroar (\"Kitty\"): 100% | Ability: Intimidate\n"
    );
    database.add<Test_BattleTracker>(
        "Switches without messages", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp", "sneasler"},
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!", "Go! Espeon!", "Espeon’s Sp. Atk rose!", "Espeon used Baton Pass!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"garchomp"}, 50, 100, StatusCondition::POISON);
            text(tracker, {"Go! Vaporeon!", "The opposing Garchomp’s Attack rose!"});
            plate(tracker, BattleSlot::OPPONENT_RIGHT, {"sneasler"}, 100, 100);
        },
        "Weather: none | Terrain: none\n"
        "Your side:\n"
        "  > Vaporeon: HP unknown, +1 sp-atk\n"
        "    Espeon: HP unknown | Moves: Baton Pass\n"
        "Opponent's side:\n"
        "  > Sneasler: 100%\n"
        "    Garchomp: 50%, poison\n"
    );
}


}
}
}
