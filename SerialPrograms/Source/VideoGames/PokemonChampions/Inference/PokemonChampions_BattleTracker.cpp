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
    return std::format("{}%", percent);
}

std::string TrackedPokemon::to_str() const{
    std::string ret = display_name();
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
    if (!abilities.empty()){
        ret += " | Abilities: " + StringTools::join(abilities, ", ", slug_to_title);
    }
    return ret;
}

void TrackedPokemon::leave(){
    active = false;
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

void BattleTracker::apply(const BattleEvent& event){
    switch (event.type){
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
        pokemon.status = StatusCondition::NONE;
        return;
    case BattleEventType::REVIVED:
        pokemon.fainted = false;
        //  The message doesn't say how much HP it has.
        pokemon.hp_ratio = -1;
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
    for (BattleSide item : {BattleSide::OWN, BattleSide::OPPONENT}){
        const TrackedSide& current = side(item);
        ret += item == BattleSide::OWN ? "Your side" : "Opponent's side";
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



//  Give messages to a tracker, and compare its state after them.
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

    database.add<Test_BattleTracker>(
        "Every Pokemon fainted", BattleFormat::SINGLES,
        std::vector<std::string>{"garchomp"},
        [=](BattleTracker& tracker){
            text(tracker, {
                "Alice sent out Garchomp!", "Go! Espeon!", "Espeon fainted!",
                "Go! Umbreon!", "Umbreon fainted!", "Go! Vaporeon!", "Vaporeon fainted!",
            });
        },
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
        "Name that isn't in the team", BattleFormat::SINGLES, FULL_TEAM,
        [=](BattleTracker& tracker){
            text(tracker, {"Alice sent out Garchomp!", "The opposing Gabite used Protect!"});
        },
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
        "Your side:\n"
        "  > Mega Staraptor: 100% | Abilities: Intimidate, Mummy\n"
        "Opponent's side:\n"
        "  > Mega Tatsugiri Curly Form: 100% | Abilities: Special Order\n"
    );
}


}
}
}
