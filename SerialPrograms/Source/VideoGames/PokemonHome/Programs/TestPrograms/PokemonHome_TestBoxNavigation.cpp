/*  Test Pokemon Home Box Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <array>
#include "Common/Cpp/Exceptions.h"
#include "CommonTools/StartupChecks/StartProgramChecks.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonHome/Programs/PokemonHome_BoxNavigation.h"
#include "VideoGames/PokemonHome/Programs/PokemonHome_BoxNavigator.h"
#include "PokemonHome_TestBoxNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{
using namespace Pokemon;

BoxNavigationDestinationRow::BoxNavigationDestinationRow(EditableTableOption& parent_table)
    : EditableTableRow(parent_table)
    , box(LockMode::LOCK_WHILE_RUNNING, 1, 1, MAX_HOME_BOXES)
    , row(LockMode::LOCK_WHILE_RUNNING, 1, 1, (uint16_t)BOX_ROWS)
    , column(LockMode::LOCK_WHILE_RUNNING, 1, 1, (uint16_t)BOX_COLS)
{
    PA_ADD_OPTION(box);
    PA_ADD_OPTION(row);
    PA_ADD_OPTION(column);
}

std::unique_ptr<EditableTableRow> BoxNavigationDestinationRow::clone() const{
    auto copy = std::make_unique<BoxNavigationDestinationRow>(parent());
    copy->box.set(box);
    copy->row.set(row);
    copy->column.set(column);
    return copy;
}

BoxCursor BoxNavigationDestinationRow::snapshot() const{
    return BoxCursor((size_t)box - 1, (size_t)row - 1, (size_t)column - 1);
}

BoxNavigationDestinationTable::BoxNavigationDestinationTable()
    : EditableTableOption_t<BoxNavigationDestinationRow>(
        "<b>Destinations</b><br>Start in HOME Box View. You can start with a Pokémon in hand. "
        "Each row is visited in order.",
        LockMode::LOCK_WHILE_RUNNING,
        true, 20
    )
{
    const std::array<std::array<uint16_t, 3>, 10> destinations{{
        {300, 1, 1}, {300, 1, 1}, {300, 5, 6}, {1, 5, 6}, {300, 5, 6},
        {1, 1, 1}, {31, 3, 4}, {1, 1, 1}, {271, 1, 1}, {1, 1, 1},
    }};
    std::vector<std::unique_ptr<EditableTableRow>> defaults;
    for (const auto& destination : destinations){
        auto entry = std::make_unique<BoxNavigationDestinationRow>(*this);
        entry->box.set(destination[0]);
        entry->row.set(destination[1]);
        entry->column.set(destination[2]);
        defaults.emplace_back(std::move(entry));
    }
    set_default(std::move(defaults));
    restore_defaults();
}

std::vector<std::string> BoxNavigationDestinationTable::make_header() const{
    return {"Box", "Row", "Column"};
}

TestBoxNavigation_Descriptor::TestBoxNavigation_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonHome:TestBoxNavigation",
        STRING_POKEMON + " Home", "Test Box Navigation",
        "",
        "Visit and verify box and slot destinations in Pokémon HOME.",
        PanelQualityStanding::DEVELOPER,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}

TestBoxNavigation::TestBoxNavigation(){
    PA_ADD_OPTION(DESTINATIONS);
}

void TestBoxNavigation::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    StartProgramChecks::check_performance_class_wired_or_wireless(context);
    const auto destinations = DESTINATIONS.snapshot<BoxCursor>();
    if (destinations.empty()){
        throw UserSetupError(env.logger(), "Add at least one HOME navigation destination.");
    }
    for (size_t index = 0; index < destinations.size(); index++){
        env.log_info("Testing HOME navigation destination " + std::to_string(index + 1)
            + " of " + std::to_string(destinations.size()) + ".");
        navigate_to_box_slot(env, context, destinations[index]);
    }
    env.log_info("Verified all " + std::to_string(destinations.size()) + " HOME navigation destinations.", COLOR_GREEN);
}

}
}
}
