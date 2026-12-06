/*  Pokemon Home Panels
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonHome_Panels.h"

#include "Programs/PokemonHome_PageSwap.h"
#include "Programs/PokemonHome_BoxSorter.h"
#include "Programs/PokemonHome_BoxSorterLivingDex.h"
#include "Programs/PokemonHome_GenerateNameOCR.h"

#include "Programs/TestPrograms/PokemonHome_ReadSummaryScreen.h"
#include "Programs/TestPrograms/PokemonHome_TestBoxNavigation.h"
#include "Programs/TestPrograms/PokemonHome_TestDatabaseGenerator.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonHome{



PanelListFactory::PanelListFactory()
    : PanelListDescriptor(
        Pokemon::STRING_POKEMON + " Home",
        RESOURCE_PATH() + "CategoryIcons/PokemonHome.png"
    )
{}

std::vector<PanelEntry> PanelListFactory::make_panels() const{
    std::vector<PanelEntry> ret;

//    ret.emplace_back("---- Settings ----");
//    ret.emplace_back(make_settings<GameSettings_Descriptor, GameSettingsPanel>());
    ret.emplace_back("---- General ----");
    ret.emplace_back(make_SingleSwitchProgram<PokemonHome::PageSwap>());
    ret.emplace_back(make_SingleSwitchProgram<PokemonHome::BoxSorter>());
    ret.emplace_back(make_SingleSwitchProgram<PokemonHome::BoxSorterLivingDex>());
    if (IS_BETA_VERSION || STATIC_GLOBALS.DEVELOPER_MODE){
    }
//    ret.emplace_back("---- Trading ----");

//    ret.emplace_back("---- Farming ----");

//    ret.emplace_back("---- Shiny Hunting ----");

    if (STATIC_GLOBALS.DEVELOPER_MODE){
        ret.emplace_back("---- Developer Tools ----");
        ret.emplace_back(make_SingleSwitchProgram<PokemonHome::GenerateNameOCRData>());
        ret.emplace_back(make_SingleSwitchProgram<PokemonHome::ReadSummaryScreen>());
        ret.emplace_back(make_SingleSwitchProgram<PokemonHome::TestBoxNavigation>());
        ret.emplace_back(make_SingleSwitchProgram<PokemonHome::TestDatabaseGenerator>());
    }

    return ret;
}




}
}
}
