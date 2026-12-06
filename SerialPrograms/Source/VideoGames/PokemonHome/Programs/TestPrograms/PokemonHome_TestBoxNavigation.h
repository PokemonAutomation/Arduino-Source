/*  Test Pokemon Home Box Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_TestBoxNavigation_H
#define PokemonAutomation_PokemonHome_TestBoxNavigation_H

#include "Common/Cpp/Options/EditableTableOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_BoxCursor.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{

class BoxNavigationDestinationRow : public EditableTableRow{
public:
    BoxNavigationDestinationRow(EditableTableOption& parent_table);
    virtual std::unique_ptr<EditableTableRow> clone() const override;
    Pokemon::BoxCursor snapshot() const;

    SimpleIntegerCell<uint16_t> box;
    SimpleIntegerCell<uint16_t> row;
    SimpleIntegerCell<uint16_t> column;
};

class BoxNavigationDestinationTable : public EditableTableOption_t<BoxNavigationDestinationRow>{
public:
    BoxNavigationDestinationTable();
    virtual std::vector<std::string> make_header() const override;
};

class TestBoxNavigation_Descriptor : public SingleSwitchProgramDescriptor{
public:
    TestBoxNavigation_Descriptor();
};

class TestBoxNavigation : public SingleSwitchProgramInstance{
public:
    using Descriptor = TestBoxNavigation_Descriptor;

    TestBoxNavigation();
    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    BoxNavigationDestinationTable DESTINATIONS;
};

}
}
}
#endif
