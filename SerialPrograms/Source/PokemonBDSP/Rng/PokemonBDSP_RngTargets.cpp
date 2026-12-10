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

//  A target with no timeline yet: only the Pokemon is known.
static BdspRngTargetInfo no_timeline(
    const char* slug, const char* display_name, BdspStaticTemplate pokemon
){
    return BdspRngTargetInfo{
        slug, display_name, std::move(pokemon),
        BdspTimelineContext{},
        /*observation_humanoids*/ 1,
        /*has_timeline*/ false,
    };
}


//  In the same order as BdspRngTarget.
static const std::vector<BdspRngTargetInfo>& target_list(){
    static const std::vector<BdspRngTargetInfo> list{
        BdspRngTargetInfo{
            "starter", "Starter",
            make_template("starter", 5, 0, 3, 31),      //  Seven males to one female.
            BdspTimelineContext{
                /*humanoids*/                     0,
                /*pokemon_models*/                2,
                /*white_delay_seconds*/           0.0,
                /*advance_delay*/                 41,
                /*advance_delay_2*/               48,
                /*advance_delay_2_after_events*/  10,
                /*plus_one_on_menu_close*/        false,
                /*advances_after_accept*/         65,
            },
            /*observation_humanoids*/ 2,
            /*has_timeline*/ true,
        },
        BdspRngTargetInfo{
            "dialga", "Dialga",
            make_template("dialga", 47, 3, 3, 255),
            BdspTimelineContext{1, 1, 2.0, 0, 0, 10, false},
            1, true,
        },
        BdspRngTargetInfo{
            "palkia", "Palkia",
            make_template("palkia", 47, 3, 3, 255),
            BdspTimelineContext{1, 1, 2.0, 0, 0, 10, false},
            1, true,
        },
        BdspRngTargetInfo{
            "giratina", "Giratina",
            make_template("giratina", 70, 3, 3, 255),
            BdspTimelineContext{1, 1, 2.0, 2, 0, 10, false},
            1, true,
        },
        BdspRngTargetInfo{
            "regirock", "Regirock",
            make_template("regirock", 70, 3, 2, 255),
            BdspTimelineContext{1, 1, 3.0, 3, 0, 10, false},
            1, true,
        },
        BdspRngTargetInfo{
            "regice", "Regice",
            make_template("regice", 70, 3, 2, 255),
            BdspTimelineContext{1, 1, 3.0, 3, 0, 10, false},
            1, true,
        },
        BdspRngTargetInfo{
            "registeel", "Registeel",
            make_template("registeel", 70, 3, 2, 255),
            BdspTimelineContext{1, 1, 3.0, 3, 0, 10, false},
            1, true,
        },
        no_timeline("cresselia", "Cresselia", make_template("cresselia", 50, 3, 3, 254, false, true)),
        BdspRngTargetInfo{
            "trainer-id", "Trainer ID / SID",
            BdspStaticTemplate{},
            BdspTimelineContext{},
            /*observation_humanoids*/ 0,
            /*has_timeline*/ false,
        },
        
        no_timeline("mesprit",   "Mesprit",         make_template("mesprit",   50, 3, 3, 255, false, true)),
        no_timeline("uxie",      "Uxie",            make_template("uxie",      50, 3, 3, 255)),
        no_timeline("azelf",     "Azelf",           make_template("azelf",     50, 3, 3, 255)),
        no_timeline("heatran",   "Heatran",         make_template("heatran",   70, 3, 3, 127)),
        no_timeline("regigigas", "Regigigas",       make_template("regigigas", 70, 3, 3, 255)),
        no_timeline("articuno",  "Articuno (SP)",   make_template("articuno",  70, 3, 2, 255)),
        no_timeline("zapdos",    "Zapdos (SP)",     make_template("zapdos",    70, 3, 2, 255)),
        no_timeline("moltres",   "Moltres (SP)",    make_template("moltres",   70, 3, 2, 255)),
        no_timeline("raikou",    "Raikou (BD)",     make_template("raikou",    70, 3, 2, 255)),
        no_timeline("entei",     "Entei (BD)",      make_template("entei",     70, 3, 2, 255)),
        no_timeline("suicune",   "Suicune (BD)",    make_template("suicune",   70, 3, 2, 255)),
        no_timeline("latias",    "Latias",          make_template("latias",    70, 3, 3, 254)),
        no_timeline("latios",    "Latios",          make_template("latios",    70, 3, 3, 0)),
        no_timeline("mewtwo",    "Mewtwo",          make_template("mewtwo",    70, 3, 2, 255)),
        no_timeline("lugia",     "Lugia (SP)",      make_template("lugia",     70, 3, 2, 255)),
        no_timeline("ho-oh",     "Ho-Oh (BD)",      make_template("ho-oh",     70, 3, 2, 255)),
        no_timeline("kyogre",    "Kyogre",          make_template("kyogre",    70, 3, 3, 255)),
        no_timeline("groudon",   "Groudon",         make_template("groudon",   70, 3, 3, 255)),
        no_timeline("rayquaza",  "Rayquaza",        make_template("rayquaza",  70, 3, 3, 255)),
        no_timeline("mew",       "Mew",             make_template("mew",        1, 3, 1, 255, true)),
        no_timeline("jirachi",   "Jirachi",         make_template("jirachi",    5, 3, 1, 255, true)),
        no_timeline("darkrai",   "Darkrai",         make_template("darkrai",   50, 3, 3, 255)),
        no_timeline("shaymin",   "Shaymin",         make_template("shaymin",   30, 3, 3, 255)),
        no_timeline("arceus",    "Arceus",          make_template("arceus",    80, 3, 3, 255)),
        no_timeline("drifloon",  "Drifloon",        make_template("drifloon",  22, 3, 3, 127)),
        no_timeline("spiritomb", "Spiritomb",       make_template("spiritomb", 25, 0, 3, 127)),
        no_timeline("rotom",     "Rotom",           make_template("rotom",     15, 0, 3, 255)),
    };
    return list;
}


const BdspRngTargetInfo& bdsp_rng_target_info(BdspRngTarget target){
    const std::vector<BdspRngTargetInfo>& list = target_list();
    size_t index = (size_t)target;
    if (index >= list.size()){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Unknown RNG target.");
    }
    return list[index];
}


const EnumDropdownDatabase<BdspRngTarget>& BdspRngTarget_Database(){
    static const EnumDropdownDatabase<BdspRngTarget> database = [](){
        EnumDropdownDatabase<BdspRngTarget> ret;
        const std::vector<BdspRngTargetInfo>& list = target_list();
        for (size_t c = 0; c < list.size(); c++){
            ret.add((BdspRngTarget)c, list[c].slug, list[c].display_name, true);
        }
        return ret;
    }();
    return database;
}




}
}
}
