/*  Pokemon Champions Panels
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonChampions_Panels.h"

#include "Programs/PokemonChampions_MatchLogger.h"
#include "Programs/PokemonChampions_OpponentTeamReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{



PanelListFactory::PanelListFactory()
    : PanelListDescriptor(
        Pokemon::STRING_POKEMON + " Champions",
        RESOURCE_PATH() + "CategoryIcons/PokemonChampions.png"
    )
{}

std::vector<PanelEntry> PanelListFactory::make_panels() const{
    std::vector<PanelEntry> ret;

    if (IS_BETA_VERSION || STATIC_GLOBALS.DEVELOPER_MODE){
        ret.emplace_back("---- Untested/Beta/WIP ----");
        ret.emplace_back(make_SingleSwitchProgram<OpponentTeamReader>());
        ret.emplace_back(make_SingleSwitchProgram<MatchLogger>());
    }

    return ret;
}



}
}
}
