/*  BDSP Summary Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_SummaryNavigation_H
#define PokemonAutomation_PokemonBDSP_SummaryNavigation_H

#include "CommonFramework/Language.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_NatureChecker.h"
#include "Pokemon/Pokemon_StatsCalculation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  What a summary screen shows. Stats that could not be read are -1.
struct BdspObservedPokemon{
    Pokemon::NatureCheckerValue nature = Pokemon::NatureCheckerValue::UnableToDetect;
    Pokemon::BdspGender gender = Pokemon::BdspGender::Genderless;
    bool gender_known = false;
    Pokemon::StatReads stats;
    Pokemon::BaseStats base_stats;
    uint8_t level = 5;
    bool shiny = false;
    bool shiny_known = false;
};


//  From the overworld, open the summary of the party member in "party_slot" (1-6) on its Trainer Memo page.
//  Slot 0 is the last party member, such as one just caught.
bool navigate_to_party_summary(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t party_slot
);

//  With a summary open on its Trainer Memo page, go back to the first page,
//  look for the shiny sparkle, and return to the Trainer Memo.
//  Returns false if it could not be read.
//  If "page" is given, it is set to a screenshot of the first page.
bool read_summary_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, bool& shiny,
    VideoSnapshot* page = nullptr
);

//  Read nature, gender and stats from a summary already open on its Trainer Memo page.
//  Leaves base_stats and level for the caller.
void read_open_summary(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    Language language,
    bool shiny,
    bool shiny_known,
    BdspObservedPokemon& observed
);


}
}
}
#endif
