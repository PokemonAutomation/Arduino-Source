/*  BDSP RNG Targets
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "PokemonBDSP_RngTargets.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


//  Ability kinds: 0 or 1 is that ability, 2 is the hidden ability, 3 is either of the two.
//  Gender ratios: 255 genderless, 254 always female, 0 always male.
static BdspStaticTemplate make_template(
    const char* species, uint8_t level, uint8_t guaranteed_ivs,
    uint8_t ability_kind, uint8_t gender_ratio,
    bool shiny_locked = false, bool roamer = false
){
    BdspStaticTemplate ret;
    ret.species = species;
    ret.level = level;
    ret.guaranteed_ivs = guaranteed_ivs;
    ret.ability_kind = ability_kind;
    ret.gender_ratio = gender_ratio;
    ret.shiny_locked = shiny_locked;
    ret.roamer = roamer;
    return ret;
}

static BdspRngTargetInfo target(
    const char* slug, BdspStaticTemplate pokemon
){
    return BdspRngTargetInfo{slug, std::move(pokemon)};
}


static const std::vector<BdspRngTargetInfo>& target_list(){
    static const std::vector<BdspRngTargetInfo> list{
        target("starter",    make_template("starter", 5, 0, 3, 31)),      //  Seven males to one female.
        target("dialga",     make_template("dialga", 47, 3, 3, 255)),
        target("palkia",     make_template("palkia", 47, 3, 3, 255)),
        target("giratina",   make_template("giratina", 70, 3, 3, 255)),
        target("regirock",   make_template("regirock", 70, 3, 2, 255)),
        target("regice",     make_template("regice", 70, 3, 2, 255)),
        target("registeel",  make_template("registeel", 70, 3, 2, 255)),
        target("cresselia",  make_template("cresselia", 50, 3, 3, 254, false, true)),
        target("mesprit",    make_template("mesprit",   50, 3, 3, 255, false, true)),
        target("uxie",       make_template("uxie",      50, 3, 3, 255)),
        target("azelf",      make_template("azelf",     50, 3, 3, 255)),
        target("heatran",    make_template("heatran",   70, 3, 3, 127)),
        target("regigigas",  make_template("regigigas", 70, 3, 3, 255)),
        target("articuno",   make_template("articuno",  70, 3, 2, 255)),  //  Shining Pearl only
        target("zapdos",     make_template("zapdos",    70, 3, 2, 255)),  //  Shining Pearl only
        target("moltres",    make_template("moltres",   70, 3, 2, 255)),  //  Shining Pearl only
        target("raikou",     make_template("raikou",    70, 3, 2, 255)),  //  Brilliant Diamond only
        target("entei",      make_template("entei",     70, 3, 2, 255)),  //  Brilliant Diamond only
        target("suicune",    make_template("suicune",   70, 3, 2, 255)),  //  Brilliant Diamond only
        target("latias",     make_template("latias",    70, 3, 3, 254)),
        target("latios",     make_template("latios",    70, 3, 3, 0)),
        target("mewtwo",     make_template("mewtwo",    70, 3, 2, 255)),
        target("lugia",      make_template("lugia",     70, 3, 2, 255)),  //  Shining Pearl only
        target("ho-oh",      make_template("ho-oh",     70, 3, 2, 255)),  //  Brilliant Diamond only
        target("kyogre",     make_template("kyogre",    70, 3, 3, 255)),
        target("groudon",    make_template("groudon",   70, 3, 3, 255)),
        target("rayquaza",   make_template("rayquaza",  70, 3, 3, 255)),
        target("mew",        make_template("mew",        1, 3, 1, 255, true)),
        target("jirachi",    make_template("jirachi",    5, 3, 1, 255, true)),
        target("darkrai",    make_template("darkrai",   50, 3, 3, 255)),
        target("shaymin",    make_template("shaymin",   30, 3, 3, 255)),
        target("arceus",     make_template("arceus",    80, 3, 3, 255)),
        target("drifloon",   make_template("drifloon",  22, 3, 3, 127)),
        target("spiritomb",  make_template("spiritomb", 25, 0, 3, 127)),
        target("rotom",      make_template("rotom",     15, 0, 3, 255)),
    };
    return list;
}


const BdspRngTargetInfo& bdsp_rng_target_info(const std::string& slug){
    for (const BdspRngTargetInfo& info : target_list()){
        if (slug == info.slug){
            return info;
        }
    }
    throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Unknown RNG target: " + slug);
}

}
}
}
