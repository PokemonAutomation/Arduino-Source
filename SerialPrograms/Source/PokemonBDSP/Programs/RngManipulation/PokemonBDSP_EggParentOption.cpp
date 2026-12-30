/*  BDSP Egg Parent Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP_EggParentOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


static IntegerEnumDropdownDatabase make_ability_database(){
    IntegerEnumDropdownDatabase database;
    database.add(EnumEntry{0, "1", "Ability 1"});
    database.add(EnumEntry{1, "2", "Ability 2"});
    database.add(EnumEntry{2, "hidden", "Hidden Ability"});
    return database;
}

BdspEggParentOption::BdspEggParentOption(std::string label, BdspEggParentKind default_kind)
    : GroupOption(std::move(label), LockMode::LOCK_WHILE_RUNNING)
    , KIND(
        "<b>Gender:</b>",
        {
            {BdspEggParentKind::Male,       "male",       "Male"},
            {BdspEggParentKind::Female,     "female",     "Female"},
            {BdspEggParentKind::Genderless, "genderless", "Genderless"},
            {BdspEggParentKind::Ditto,      "ditto",      "Ditto"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        default_kind
    )
    , IV_HP     ("<b>HP IV:</b>",      LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_ATK    ("<b>Atk IV:</b>",     LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_DEF    ("<b>Def IV:</b>",     LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_SPATK  ("<b>SpAtk IV:</b>",   LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_SPDEF  ("<b>SpDef IV:</b>",   LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , IV_SPEED  ("<b>Speed IV:</b>",   LockMode::LOCK_WHILE_RUNNING, 31, 0, 31)
    , ABILITY(
        "<b>Ability:</b>",
        make_ability_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , NATURE(
        "<b>Nature:</b>",
        bdsp_nature_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , ITEM(
        "<b>Held item:</b>",
        {
            {BdspEggParentItem::None,        "none",         "None of these"},
            {BdspEggParentItem::Everstone,   "everstone",    "Everstone"},
            {BdspEggParentItem::DestinyKnot, "destiny-knot", "Destiny Knot"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        BdspEggParentItem::None
    )
{
    PA_ADD_OPTION(KIND);
    PA_ADD_OPTION(IV_HP);
    PA_ADD_OPTION(IV_ATK);
    PA_ADD_OPTION(IV_DEF);
    PA_ADD_OPTION(IV_SPATK);
    PA_ADD_OPTION(IV_SPDEF);
    PA_ADD_OPTION(IV_SPEED);
    PA_ADD_OPTION(ABILITY);
    PA_ADD_OPTION(NATURE);
    PA_ADD_OPTION(ITEM);
}

BdspEggParent BdspEggParentOption::parent() const{
    BdspEggParent parent;
    parent.kind = KIND;
    parent.ivs.hp = IV_HP;
    parent.ivs.attack = IV_ATK;
    parent.ivs.defense = IV_DEF;
    parent.ivs.spatk = IV_SPATK;
    parent.ivs.spdef = IV_SPDEF;
    parent.ivs.speed = IV_SPEED;
    parent.ability = (uint8_t)ABILITY.current_value();
    parent.nature = (uint8_t)NATURE.current_value();
    parent.everstone = ITEM == BdspEggParentItem::Everstone;
    parent.destiny_knot = ITEM == BdspEggParentItem::DestinyKnot;
    return parent;
}



}
}
}
