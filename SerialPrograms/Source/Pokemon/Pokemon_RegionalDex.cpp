/*  Pokemon Regional Dex
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Pokemon_RegionalDex.h"

namespace PokemonAutomation{
namespace Pokemon{


const EnumStringMap<RegionalDex>& REGIONAL_DEX_SLUGS(){
    static const EnumStringMap<RegionalDex> database{
        {RegionalDex::NONE, "none"},
        {RegionalDex::KANTO, "kanto"},
        {RegionalDex::GALAR, "galar"},
        {RegionalDex::ISLE_OF_ARMOR, "isle-of-armor"},
        {RegionalDex::CROWN_TUNDRA, "crown-tundra"},
        {RegionalDex::SINNOH, "sinnoh"},
        {RegionalDex::HISUI, "hisui"},
        {RegionalDex::PALDEA, "paldea"},
        {RegionalDex::KITAKAMI, "kitakami"},
        {RegionalDex::BLUEBERRY, "blueberry"},
        {RegionalDex::LUMIOSE, "lumiose"},
        {RegionalDex::HYPERSPACE, "hyperspace"},
        {RegionalDex::MEGA_EVOLUTION, "mega-evolution"},
        {RegionalDex::POKOPIA, "pokopia"},
        {RegionalDex::POKOPIA_EVENT, "pokopia-event"},
        {RegionalDex::POKOPIA_BASIN, "pokopia-basin"},
    };
    return database;
}


}
}
