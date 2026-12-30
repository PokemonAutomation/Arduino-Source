/*  BDSP Egg Parent Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EggParentOption_H
#define PokemonAutomation_PokemonBDSP_EggParentOption_H

#include <stdint.h>
#include <string>
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/GroupOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Pokemon/Pokemon_BdspEggRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspEggParentItem{
    None,
    Everstone,
    DestinyKnot,
};

//  One parent, as it is in the party.
class BdspEggParentOption : public GroupOption{
public:
    BdspEggParentOption(std::string label, Pokemon::BdspEggParentKind default_kind);

    Pokemon::BdspEggParent parent() const;

public:
    EnumDropdownOption<Pokemon::BdspEggParentKind> KIND;
    SimpleIntegerOption<uint8_t> IV_HP;
    SimpleIntegerOption<uint8_t> IV_ATK;
    SimpleIntegerOption<uint8_t> IV_DEF;
    SimpleIntegerOption<uint8_t> IV_SPATK;
    SimpleIntegerOption<uint8_t> IV_SPDEF;
    SimpleIntegerOption<uint8_t> IV_SPEED;
    IntegerEnumDropdownOption ABILITY;
    IntegerEnumDropdownOption NATURE;
    EnumDropdownOption<BdspEggParentItem> ITEM;
};



}
}
}
#endif
