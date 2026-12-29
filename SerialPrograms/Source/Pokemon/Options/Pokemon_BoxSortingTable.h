/*  Box Sorting Table
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_BoxSortingTable_H
#define PokemonAutomation_Pokemon_BoxSortingTable_H

#include "Common/Cpp/Options/EditableTableOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"

namespace PokemonAutomation{
namespace Pokemon{

enum class SortingRuleType
{
    NationalDexNo,
    Shiny,
    Gigantamax,
    Alpha,
    Ball_Slug,
    Gender,
    Type,
    Tera_Type,
    Origin_Mark,
    Nature,
    Language_of_Origin,
    Ability,
    Level,
    RegionalDexNo,
};

struct SortingRule
{
    SortingRuleType sort_type = SortingRuleType::NationalDexNo;
    bool reverse = false;
};

class BoxSortingRow : public EditableTableRow{
public:
    BoxSortingRow(EditableTableOption& parent_table);
    virtual std::unique_ptr<EditableTableRow> clone() const;

public:
    EnumDropdownCell<SortingRuleType> sort_type;
    BooleanCheckBoxCell reverse;
};


//  Helper base class to ensure database is initialized before table construction
class BoxSortingTableDatabaseHelper{
protected:
    BoxSortingTableDatabaseHelper(
        std::shared_ptr<const EnumDropdownDatabase<SortingRuleType>> database,
        SortingRuleType default_dex_rule
    )
        : m_database(std::move(database))
        , m_default_dex_rule(default_dex_rule)
    {}

    std::shared_ptr<const EnumDropdownDatabase<SortingRuleType>> m_database;
    SortingRuleType m_default_dex_rule;
};


class BoxSortingTable : private BoxSortingTableDatabaseHelper, public EditableTableOption_t<BoxSortingRow>{
public:
    BoxSortingTable(
        std::string label,
        const std::vector<SortingRuleType>& allowed_rules,
        SortingRuleType default_dex_rule = SortingRuleType::NationalDexNo
    );

    std::vector<SortingRule> preferences() const;

    virtual std::vector<std::string> make_header() const;

    std::vector<std::unique_ptr<EditableTableRow>> make_defaults();

    const EnumDropdownDatabase<SortingRuleType>& database() const;
    SortingRuleType default_dex_rule() const{ return m_default_dex_rule; }
};





}
}
#endif
