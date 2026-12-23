/*  BDSP RNG Filter
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngFilter_H
#define PokemonAutomation_PokemonBDSP_RngFilter_H

#include <stdint.h>
#include <string>
#include <vector>
#include "Common/Cpp/Options/EditableTableOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/IntegerRangeOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_NatureChecker.h"
#include "Pokemon/Pokemon_StatsCalculation.h"
#include "Pokemon/Options/Pokemon_StatsHuntFilter.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspShinyFilter{
    Anything,
    NotShiny,
    Shiny,      //  star or square
    Star,
    Square,
};

enum class BdspAbilityFilter{
    Any,
    Ability1,
    Ability2,
    Hidden,
};


class BdspRngFilterTable;
class BdspRngFilterRow : public EditableTableRow{
public:
    BdspRngFilterRow(EditableTableOption& parent_table);
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    bool matches(
        Pokemon::BdspShiny shiny,
        Pokemon::StatsHuntGenderFilter gender,
        Pokemon::NatureCheckerValue nature,
        BdspAbilityFilter ability,
        uint8_t height, uint8_t weight,
        const Pokemon::IvRanges& ivs
    ) const;

    //  Whether the row can still match once the height and weight are decided,
    //  and the shininess too when "shiny_known" is false.
    bool could_match(
        Pokemon::BdspShiny shiny, bool shiny_known,
        Pokemon::StatsHuntGenderFilter gender,
        Pokemon::NatureCheckerValue nature,
        BdspAbilityFilter ability,
        const Pokemon::IvRanges& ivs
    ) const;

private:
    bool match_shiny(Pokemon::BdspShiny actual) const;
    static bool match_iv(const IntegerRangeCell<uint8_t>& desired, const Pokemon::IvRange& actual);

public:
    //  "misc.shiny" is not used, since it has no star or square.
    Pokemon::StatsHuntRowMisc misc;

    EnumDropdownCell<BdspShinyFilter> shiny;

    EnumDropdownCell<BdspAbilityFilter> ability;

    IntegerRangeCell<uint8_t> iv_hp;
    IntegerRangeCell<uint8_t> iv_atk;
    IntegerRangeCell<uint8_t> iv_def;
    IntegerRangeCell<uint8_t> iv_spatk;
    IntegerRangeCell<uint8_t> iv_spdef;
    IntegerRangeCell<uint8_t> iv_speed;

    IntegerRangeCell<uint8_t> height;
    IntegerRangeCell<uint8_t> weight;
};


//  The table copied once.
//  Calling get_action() on the table itself clones every row on every call,
//  which is far too slow for a scan running over millions of advances.
class BdspRngFilterSnapshot{
public:
    explicit BdspRngFilterSnapshot(std::vector<std::unique_ptr<BdspRngFilterRow>> rows);

    Pokemon::StatsHuntAction get_action(
        Pokemon::BdspShiny shiny,
        Pokemon::StatsHuntGenderFilter gender,
        Pokemon::NatureCheckerValue nature,
        BdspAbilityFilter ability,
        uint8_t height, uint8_t weight,
        const Pokemon::IvRanges& ivs
    ) const;

    //  Whether a row that does not discard can still match once the height and weight are decided,
    //  and the shininess too when "shiny_known" is false.
    bool could_match(
        Pokemon::BdspShiny shiny, bool shiny_known,
        Pokemon::StatsHuntGenderFilter gender,
        Pokemon::NatureCheckerValue nature,
        BdspAbilityFilter ability,
        const Pokemon::IvRanges& ivs
    ) const;

private:
    std::vector<std::unique_ptr<BdspRngFilterRow>> m_rows;
};


class BdspRngFilterTable : public EditableTableOption_t<BdspRngFilterRow>{
public:
    //  Starts with one row, for any shiny.
    //  Only eggs can have a hidden ability, so only they should set "p_allow_hidden_ability".
    BdspRngFilterTable(
        const std::string& label,
        const Pokemon::StatsHuntMiscFeatureFlags& p_feature_flags,
        bool p_allow_hidden_ability = false
    );
    virtual std::vector<std::string> make_header() const override;

    BdspRngFilterSnapshot make_snapshot() const;

    Pokemon::StatsHuntAction get_action(
        Pokemon::BdspShiny shiny,
        Pokemon::StatsHuntGenderFilter gender,
        Pokemon::NatureCheckerValue nature,
        BdspAbilityFilter ability,
        uint8_t height, uint8_t weight,
        const Pokemon::IvRanges& ivs
    ) const;

public:
    const Pokemon::StatsHuntMiscFeatureFlags feature_flags;
    const bool allow_hidden_ability;
};


//  The filter's gender for a generated Pokemon.
Pokemon::StatsHuntGenderFilter bdsp_gender_filter(Pokemon::BdspGender gender);

//  The filter's ability for a generated Pokemon: 0 or 1, or 2 for the hidden ability.
BdspAbilityFilter bdsp_ability_filter(uint8_t ability);

//  Each IV as a range of one value.
Pokemon::IvRanges bdsp_exact_ivs(const Pokemon::BdspIVs& ivs);

//  Whether a generated Pokemon, with everything decided, passes the filters.
bool bdsp_filter_wants(const BdspRngFilterSnapshot& filters, const Pokemon::BdspPokemonResult& pokemon);


}
}
}
#endif
