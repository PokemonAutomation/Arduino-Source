/*  Box Sorter
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonLZA_BoxSorter_H
#define PokemonAutomation_PokemonLZA_BoxSorter_H

#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Options/Pokemon_BoxSortingTable.h"


namespace PokemonAutomation{
    class UnitTestDatabase;
namespace NintendoSwitch{
namespace PokemonLZA{

void add_tests_BoxSorterDexIdentity(UnitTestDatabase& database);

class BoxSorter_Descriptor : public SingleSwitchProgramDescriptor{
public:
    BoxSorter_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};

class BoxSorter : public SingleSwitchProgramInstance{
public:
    using Descriptor = BoxSorter_Descriptor;
    BoxSorter();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    SimpleIntegerOption<uint16_t> NUM_BOXES;
    // SimpleIntegerOption<uint16_t> VIDEO_DELAY;
    // SimpleIntegerOption<uint16_t> GAME_DELAY;
    Pokemon::BoxSortingTable SORT_TABLE;
    StringOption OUTPUT_FILE;
    BooleanCheckBoxOption DRY_RUN;
    EventNotificationsOption NOTIFICATIONS;

};

}
}
}
#endif
