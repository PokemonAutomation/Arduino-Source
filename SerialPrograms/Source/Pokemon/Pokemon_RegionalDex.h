/*  Pokemon Regional Dex
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_RegionalDex_H
#define PokemonAutomation_Pokemon_RegionalDex_H

#include "Common/Cpp/EnumStringMap.h"

namespace PokemonAutomation{
namespace Pokemon{


enum class RegionalDex{
    NONE,
    KANTO,
    GALAR,
    ISLE_OF_ARMOR,
    CROWN_TUNDRA,
    SINNOH,
    HISUI,
    PALDEA,
    KITAKAMI,
    BLUEBERRY,
    LUMIOSE,
    HYPERSPACE,
    MEGA_EVOLUTION,
    POKOPIA,
    POKOPIA_EVENT,
    POKOPIA_BASIN,
};
const EnumStringMap<RegionalDex>& REGIONAL_DEX_SLUGS();


}
}
#endif
