/*  BDSP Fishing Navigation
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "CommonTools/Async/InferenceRoutines.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_LocationsDatabase.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/PokemonBDSP_Navigation.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_ItemWheelDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MarkFinder.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP_FishingNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


RodInfo rod_info(BdspFishingRod rod){
    switch (rod){
    case BdspFishingRod::OldRod:    return {"oldrod",   BdspEncounterType::OldRod,   25};
    case BdspFishingRod::GoodRod:   return {"goodrod",  BdspEncounterType::GoodRod,  50};
    case BdspFishingRod::SuperRod:  return {"superrod", BdspEncounterType::SuperRod, 75};
    }
    return {"oldrod", BdspEncounterType::OldRod, 25};
}

StringSelectDatabase make_fishing_locations_database(){
    StringSelectDatabase all = make_locations_database("PokemonBDSP/Rng/Locations.json");
    const auto* fishing = bdsp_encounters(BdspGameVersion::BrilliantDiamond).get_nothrow("oldrod");
    StringSelectDatabase database;
    for (const StringSelectEntry& entry : all.case_list()){
        if (fishing != nullptr && fishing->find(entry.slug) != fishing->end()){
            database.add_entry(entry);
        }
    }
    return database;
}

StringSelectDatabase make_fishing_species_database(const std::vector<EncounterSlot>* slots, bool feebas){
    StringSelectDatabase database = make_slot_species_database(slots);
    if (feebas){
        add_species_entry(database, BDSP_FEEBAS);
    }
    return database;
}


bool open_item_wheel(SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure){
    if (!close_overworld_dialog(env.console, context)){
        failure = "could not close the dialogue box";
        return false;
    }
    pbf_mash_button(context, BUTTON_PLUS, 1000ms);
    context.wait_for_all_requests();
    ItemWheelWatcher wheel_open(true);
    if (wait_until(env.console, context, 3000ms, {wheel_open}) < 0){
        failure = "the registered item wheel never opened";
        return false;
    }
    return true;
}

bool wait_for_cast(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    bool& bite, std::string& failure
){
    ItemWheelWatcher wheel_closed(false);
    if (wait_until(env.console, context, 2000ms, {wheel_closed}) < 0){
        failure = "the item wheel stayed open, so the rod was not used";
        return false;
    }

    //  A dialogue box without a bite first means that nothing bit.
    MarkDetector mark(env.console, {0.4, 0.2, 0.2, 0.5});
    ShortDialogWatcher no_bite;
    int ret = wait_until(env.console, context, 30000ms, {mark, no_bite});
    if (ret < 0){
        failure = "never saw how the cast ended";
        return false;
    }
    bite = ret == 0;
    return true;
}


bool hook_bite(SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::string& failure){
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();

    ShortDialogWatcher landed;
    if (wait_until(env.console, context, 5000ms, {landed}) != 0){
        failure = "\"Landed a " + STRING_POKEMON + "!\" never came up";
        return false;
    }
    return true;
}




}
}
}
