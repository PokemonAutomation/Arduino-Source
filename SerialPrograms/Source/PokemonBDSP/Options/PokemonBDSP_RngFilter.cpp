/*  BDSP RNG Filter
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Logging/Logger.h"
#include "PokemonBDSP_RngFilter.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


const uint8_t BDSP_HEIGHT_MIN = 0;
const uint8_t BDSP_HEIGHT_MAX = 255;
const uint8_t BDSP_WEIGHT_MIN = 0;
const uint8_t BDSP_WEIGHT_MAX = 255;


static const EnumDropdownDatabase<BdspShinyFilter>& shiny_filter_database(){
    static const EnumDropdownDatabase<BdspShinyFilter> database({
        {BdspShinyFilter::Anything, "anything",     "Anything"},
        {BdspShinyFilter::NotShiny, "not-shiny",    "Not Shiny"},
        {BdspShinyFilter::Shiny,    "shiny",        "Shiny"},
        {BdspShinyFilter::Star,     "star-shiny",   "Star Shiny"},
        {BdspShinyFilter::Square,   "square-shiny", "Square Shiny"},
    });
    return database;
}

static const EnumDropdownDatabase<BdspAbilityFilter>& ability_filter_database(bool allow_hidden){
    static const EnumDropdownDatabase<BdspAbilityFilter> regular({
        {BdspAbilityFilter::Any,        "any",      "Any"},
        {BdspAbilityFilter::Ability1,   "1",        "Ability 1"},
        {BdspAbilityFilter::Ability2,   "2",        "Ability 2"},
    });
    static const EnumDropdownDatabase<BdspAbilityFilter> with_hidden({
        {BdspAbilityFilter::Any,        "any",      "Any"},
        {BdspAbilityFilter::Ability1,   "1",        "Ability 1"},
        {BdspAbilityFilter::Ability2,   "2",        "Ability 2"},
        {BdspAbilityFilter::Hidden,     "hidden",   "Hidden Ability"},
    });
    return allow_hidden ? with_hidden : regular;
}


BdspRngFilterRow::BdspRngFilterRow(EditableTableOption& parent_table)
    : EditableTableRow(parent_table)
    , misc(static_cast<const BdspRngFilterTable&>(parent_table).feature_flags)
    , shiny(shiny_filter_database(), LockMode::UNLOCK_WHILE_RUNNING, BdspShinyFilter::Anything)
    , ability(
        ability_filter_database(
            static_cast<const BdspRngFilterTable&>(parent_table).allow_hidden_ability
        ),
        LockMode::UNLOCK_WHILE_RUNNING,
        BdspAbilityFilter::Any
    )
    , iv_hp(LockMode::UNLOCK_WHILE_RUNNING, 0, 31, 0, 0, 0, 31, 31, 31)
    , iv_atk(LockMode::UNLOCK_WHILE_RUNNING, 0, 31, 0, 0, 0, 31, 31, 31)
    , iv_def(LockMode::UNLOCK_WHILE_RUNNING, 0, 31, 0, 0, 0, 31, 31, 31)
    , iv_spatk(LockMode::UNLOCK_WHILE_RUNNING, 0, 31, 0, 0, 0, 31, 31, 31)
    , iv_spdef(LockMode::UNLOCK_WHILE_RUNNING, 0, 31, 0, 0, 0, 31, 31, 31)
    , iv_speed(LockMode::UNLOCK_WHILE_RUNNING, 0, 31, 0, 0, 0, 31, 31, 31)
    , height(
        LockMode::UNLOCK_WHILE_RUNNING,
        BDSP_HEIGHT_MIN, BDSP_HEIGHT_MAX, BDSP_HEIGHT_MIN, BDSP_HEIGHT_MIN,
        BDSP_HEIGHT_MIN, BDSP_HEIGHT_MAX, BDSP_HEIGHT_MAX, BDSP_HEIGHT_MAX
    )
    , weight(
        LockMode::UNLOCK_WHILE_RUNNING,
        BDSP_WEIGHT_MIN, BDSP_WEIGHT_MAX, BDSP_WEIGHT_MIN, BDSP_WEIGHT_MIN,
        BDSP_WEIGHT_MIN, BDSP_WEIGHT_MAX, BDSP_WEIGHT_MAX, BDSP_WEIGHT_MAX
    )
{
    if (misc.feature_flags.action)  PA_ADD_OPTION(misc.action);
    //  Keep the name it was saved under before star and square were added.
    if (misc.feature_flags.shiny)   add_option(shiny, "misc.shiny");
    if (misc.feature_flags.gender)  PA_ADD_OPTION(misc.gender);
    if (misc.feature_flags.nature)  PA_ADD_OPTION(misc.nature);
    PA_ADD_OPTION(ability);
    PA_ADD_OPTION(iv_hp);
    PA_ADD_OPTION(iv_atk);
    PA_ADD_OPTION(iv_def);
    PA_ADD_OPTION(iv_spatk);
    PA_ADD_OPTION(iv_spdef);
    PA_ADD_OPTION(iv_speed);
    PA_ADD_OPTION(height);
    PA_ADD_OPTION(weight);
}
std::unique_ptr<EditableTableRow> BdspRngFilterRow::clone() const{
    std::unique_ptr<BdspRngFilterRow> ret(new BdspRngFilterRow(parent()));
    ret->misc.set(misc);
    ret->shiny.set(shiny);
    ret->ability.set(ability);
    ret->iv_hp.set(iv_hp);
    ret->iv_atk.set(iv_atk);
    ret->iv_def.set(iv_def);
    ret->iv_spatk.set(iv_spatk);
    ret->iv_spdef.set(iv_spdef);
    ret->iv_speed.set(iv_speed);
    ret->height.set(height);
    ret->weight.set(weight);
    return ret;
}
bool BdspRngFilterRow::match_shiny(BdspShiny actual) const{
    switch (shiny){
    case BdspShinyFilter::Anything: return true;
    case BdspShinyFilter::NotShiny: return actual == BdspShiny::None;
    case BdspShinyFilter::Shiny:    return actual != BdspShiny::None;
    case BdspShinyFilter::Star:     return actual == BdspShiny::Star;
    case BdspShinyFilter::Square:   return actual == BdspShiny::Square;
    }
    return false;
}
bool BdspRngFilterRow::match_iv(
    const IntegerRangeCell<uint8_t>& desired, const IvRange& actual
){
    uint8_t lo, hi;
    desired.current_values(lo, hi);
    if (lo == 0 && hi == 31){
        return true;
    }
    if (actual.high < (int8_t)lo){
        return false;
    }
    if ((int8_t)hi < actual.low){
        return false;
    }
    return true;
}
bool BdspRngFilterRow::matches(
    BdspShiny shiny,
    StatsHuntGenderFilter gender,
    NatureCheckerValue nature,
    BdspAbilityFilter ability,
    uint8_t height, uint8_t weight,
    const IvRanges& ivs
) const{
    if (!match_shiny(shiny) || !misc.matches(shiny != BdspShiny::None, gender, nature)){
        return false;
    }

    BdspAbilityFilter filter_ability = this->ability;
    if (filter_ability != ability && filter_ability != BdspAbilityFilter::Any){
        return false;
    }

    uint8_t height_lo, height_hi;
    this->height.current_values(height_lo, height_hi);
    if (height < height_lo || height_hi < height){
        return false;
    }

    uint8_t weight_lo, weight_hi;
    this->weight.current_values(weight_lo, weight_hi);
    if (weight < weight_lo || weight_hi < weight){
        return false;
    }

    if (!match_iv(iv_hp, ivs.hp)){
        return false;
    }
    if (!match_iv(iv_atk, ivs.attack)){
        return false;
    }
    if (!match_iv(iv_def, ivs.defense)){
        return false;
    }
    if (!match_iv(iv_spatk, ivs.spatk)){
        return false;
    }
    if (!match_iv(iv_spdef, ivs.spdef)){
        return false;
    }
    if (!match_iv(iv_speed, ivs.speed)){
        return false;
    }

    return true;
}


bool BdspRngFilterRow::could_match(
    BdspShiny shiny, bool shiny_known,
    StatsHuntGenderFilter gender,
    NatureCheckerValue nature,
    BdspAbilityFilter ability,
    const IvRanges& ivs
) const{
    uint8_t height_lo, height_hi;
    this->height.current_values(height_lo, height_hi);
    if (height_hi < height_lo){
        return false;
    }
    uint8_t weight_lo, weight_hi;
    this->weight.current_values(weight_lo, weight_hi);
    if (weight_hi < weight_lo){
        return false;
    }
    if (shiny_known){
        return matches(shiny, gender, nature, ability, height_lo, weight_lo, ivs);
    }
    for (BdspShiny possible : {BdspShiny::None, BdspShiny::Star, BdspShiny::Square}){
        if (matches(possible, gender, nature, ability, height_lo, weight_lo, ivs)){
            return true;
        }
    }
    return false;
}


BdspRngFilterTable::BdspRngFilterTable(
    const std::string& label,
    const StatsHuntMiscFeatureFlags& p_feature_flags,
    bool p_allow_hidden_ability
)
    : EditableTableOption_t<BdspRngFilterRow>(label, LockMode::UNLOCK_WHILE_RUNNING)
    , feature_flags(p_feature_flags)
    , allow_hidden_ability(p_allow_hidden_ability)
{
    std::vector<std::unique_ptr<EditableTableRow>> defaults;
    auto row = std::make_unique<BdspRngFilterRow>(*this);
    row->shiny.set(BdspShinyFilter::Shiny);
    defaults.emplace_back(std::move(row));
    set_default(std::move(defaults));
    restore_defaults();
}
std::vector<std::string> BdspRngFilterTable::make_header() const{
    std::vector<std::string> ret;
    if (feature_flags.action){
        ret.emplace_back("Action");
    }
    if (feature_flags.shiny){
        ret.emplace_back("Shininess");
    }
    if (feature_flags.gender){
        ret.emplace_back("Gender");
    }
    if (feature_flags.nature){
        ret.emplace_back("Nature");
    }

    ret.emplace_back("Ability");

    ret.emplace_back("HP");
    ret.emplace_back("Atk");
    ret.emplace_back("Def");
    ret.emplace_back("SpAtk");
    ret.emplace_back("SpDef");
    ret.emplace_back("Spd");

    ret.emplace_back("Height");
    ret.emplace_back("Weight");

    return ret;
}
BdspRngFilterSnapshot BdspRngFilterTable::make_snapshot() const{
    return BdspRngFilterSnapshot(copy_snapshot());
}
StatsHuntAction BdspRngFilterTable::get_action(
    BdspShiny shiny,
    StatsHuntGenderFilter gender,
    NatureCheckerValue nature,
    BdspAbilityFilter ability,
    uint8_t height, uint8_t weight,
    const IvRanges& ivs
) const{
    return make_snapshot().get_action(shiny, gender, nature, ability, height, weight, ivs);
}


BdspRngFilterSnapshot::BdspRngFilterSnapshot(std::vector<std::unique_ptr<BdspRngFilterRow>> rows)
    : m_rows(std::move(rows))
{}
bool BdspRngFilterSnapshot::could_match(
    BdspShiny shiny, bool shiny_known,
    StatsHuntGenderFilter gender,
    NatureCheckerValue nature,
    BdspAbilityFilter ability,
    const IvRanges& ivs
) const{
    for (const std::unique_ptr<BdspRngFilterRow>& row : m_rows){
        if (row->misc.action != StatsHuntAction::Discard
            && row->could_match(shiny, shiny_known, gender, nature, ability, ivs)
        ){
            return true;
        }
    }
    return false;
}
StatsHuntAction BdspRngFilterSnapshot::get_action(
    BdspShiny shiny,
    StatsHuntGenderFilter gender,
    NatureCheckerValue nature,
    BdspAbilityFilter ability,
    uint8_t height, uint8_t weight,
    const IvRanges& ivs
) const{
    StatsHuntAction action = StatsHuntAction::Discard;
    for (size_t c = 0; c < m_rows.size(); c++){
        const BdspRngFilterRow& filter = *m_rows[c];

        if (!filter.matches(shiny, gender, nature, ability, height, weight, ivs)){
            continue;
        }

        StatsHuntAction filter_action = filter.misc.action;

        //  No action matched so far. Take the current action and continue.
        if (action == StatsHuntAction::Discard){
            action = filter_action;
            continue;
        }

        //  Conflicting actions.
        if (action != filter_action){
            global_logger_tagged().error(
                "Multiple filters matched with conflicting actions. Stopping program..."
            );
            return StatsHuntAction::StopProgram;
        }
    }
    return action;
}


StatsHuntGenderFilter bdsp_gender_filter(BdspGender gender){
    switch (gender){
    case BdspGender::Male:   return StatsHuntGenderFilter::Male;
    case BdspGender::Female: return StatsHuntGenderFilter::Female;
    default:                 return StatsHuntGenderFilter::Genderless;
    }
}

BdspAbilityFilter bdsp_ability_filter(uint8_t ability){
    switch (ability){
    case 0:  return BdspAbilityFilter::Ability1;
    case 1:  return BdspAbilityFilter::Ability2;
    default: return BdspAbilityFilter::Hidden;
    }
}

IvRanges bdsp_exact_ivs(const BdspIVs& ivs){
    auto exactly = [](uint8_t iv){ return IvRange{(int8_t)iv, (int8_t)iv}; };
    IvRanges ret;
    ret.hp      = exactly(ivs.hp);
    ret.attack  = exactly(ivs.attack);
    ret.defense = exactly(ivs.defense);
    ret.spatk   = exactly(ivs.spatk);
    ret.spdef   = exactly(ivs.spdef);
    ret.speed   = exactly(ivs.speed);
    return ret;
}

bool bdsp_filter_wants(const BdspRngFilterSnapshot& filters, const BdspPokemonResult& pokemon){
    return filters.get_action(
        pokemon.shiny,
        bdsp_gender_filter(pokemon.gender),
        bdsp_nature_to_checker_value(pokemon.nature),
        bdsp_ability_filter(pokemon.ability),
        pokemon.height, pokemon.weight,
        bdsp_exact_ivs(pokemon.ivs)
    ) != StatsHuntAction::Discard;
}


}
}
}
