/*  Box Sorter Table
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include "Pokemon_BoxSortingTable.h"

namespace PokemonAutomation{
namespace Pokemon{


const EnumDropdownDatabase<SortingRuleType>& SortingRuleType_Database(){
    static const EnumDropdownDatabase<SortingRuleType> database({
        {SortingRuleType::NationalDexNo, "national_dex", "National Dex Number"},
        {SortingRuleType::RegionalDexNo, "regional_dex", "Regional Dex Number"},
        {SortingRuleType::Level,     "level",   "Level"},
        {SortingRuleType::Shiny,    "shiny",    "Shiny"},
        {SortingRuleType::Gigantamax,    "gigantamax",    "Gigantamax"},
        {SortingRuleType::Alpha, "alpha", "Alpha"},
        {SortingRuleType::Ball_Slug,    "ball_slug",    "Ball Type"},
        {SortingRuleType::Gender,    "gender",    "Gender (Male, Female, Genderless)"},
        {SortingRuleType::Nature, "nature", "Nature"},
        {SortingRuleType::Ability, "ability", "Ability"},
        {SortingRuleType::Origin_Mark, "origin_mark", "Origin Mark"},
        {SortingRuleType::Language_of_Origin, "language_of_origin", "Language of Origin"},
        //{SortingRuleType::Type,    "type",    "Types"}, Mainly used for testing. The order of the PokemonType Enum is not the most intuitive for sorting.
    });
    return database;
}



BoxSortingRow::BoxSortingRow(EditableTableOption& parent_table)
    : EditableTableRow(parent_table)
    , sort_type(
        static_cast<BoxSortingTable&>(parent_table).database(),
        LockMode::LOCK_WHILE_RUNNING,
        static_cast<BoxSortingTable&>(parent_table).default_dex_rule()
    )
    , reverse(LockMode::LOCK_WHILE_RUNNING, false)
{
    PA_ADD_OPTION(sort_type);
    PA_ADD_OPTION(reverse);
}
std::unique_ptr<EditableTableRow> BoxSortingRow::clone() const{
    std::unique_ptr<BoxSortingRow> ret(new BoxSortingRow(parent()));
    ret->sort_type.set_value(sort_type.current_value());
    ret->reverse = reverse.current_value();
    return ret;
}


BoxSortingTable::BoxSortingTable(
    std::string label,
    const std::vector<SortingRuleType>& allowed_rules,
    SortingRuleType default_dex_rule
)
    : BoxSortingTableDatabaseHelper([&allowed_rules, default_dex_rule](){
        //  Build custom database from allowed rules
        const EnumDropdownDatabase<SortingRuleType>& full_db = SortingRuleType_Database();
        auto custom_db = std::make_shared<EnumDropdownDatabase<SortingRuleType>>();

        for (SortingRuleType rule : allowed_rules){
            const EnumEntry* entry = full_db.find(rule);
            if (entry != nullptr){
                //  Keep the client's existing "dex" setting on its default dex rule.
                custom_db->add(rule, rule == default_dex_rule ? "dex" : entry->slug, entry->display, entry->enabled);
            }
        }

        return custom_db;
    }(), default_dex_rule)
    , EditableTableOption_t<BoxSortingRow>(
        std::move(label),
        LockMode::LOCK_WHILE_RUNNING,
        make_defaults()
    )
{}


std::vector<SortingRule> BoxSortingTable::preferences() const{
    std::vector<std::unique_ptr<BoxSortingRow>> table = copy_snapshot();
    std::vector<SortingRule> selections;
    for (const std::unique_ptr<BoxSortingRow>& row : table){
        SortingRule selection;
        selection.sort_type = SortingRuleType(row->sort_type.current_value());
        selection.reverse = row->reverse.current_value();

        selections.emplace_back(selection);
    }
    if (!selections.empty() && std::none_of(selections.begin(), selections.end(), [](const SortingRule& rule){
        return rule.sort_type == SortingRuleType::NationalDexNo || rule.sort_type == SortingRuleType::RegionalDexNo;
    })){
        selections.push_back({m_default_dex_rule, false});
    }
    return selections;
}




std::vector<std::string> BoxSortingTable::make_header() const{
    return std::vector<std::string>{
        "Criteria", "Reverse",
    };
}

std::vector<std::unique_ptr<EditableTableRow>> BoxSortingTable::make_defaults(){
    std::vector<std::unique_ptr<EditableTableRow>> ret;
    ret.emplace_back(std::make_unique<BoxSortingRow>(*this));
    return ret;
}

const EnumDropdownDatabase<SortingRuleType>& BoxSortingTable::database() const{
    return *m_database;
}









}
}
