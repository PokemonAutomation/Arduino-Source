/*  BDSP RNG Databases
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <cctype>
#include "Common/Cpp/Exceptions.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "VideoGames/PokemonSwSh/Resources/PokemonSwSh_PokemonSprites.h"
#include "PokemonBDSP_RngDatabases.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


const EnumDropdownDatabase<BdspGameVersion>& BdspGameVersion_Database(){
    static const EnumDropdownDatabase<BdspGameVersion> database({
        {BdspGameVersion::BrilliantDiamond, "bd", "Brilliant Diamond"},
        {BdspGameVersion::ShiningPearl,     "sp", "Shining Pearl"},
    });
    return database;
}

const IntegerEnumDropdownDatabase& bdsp_nature_database(){
    static const IntegerEnumDropdownDatabase database = [](){
        IntegerEnumDropdownDatabase ret;
        for (uint8_t c = 0; c < 25; c++){
            std::string name = bdsp_nature_name(c);
            std::string slug = name;
            for (char& ch : slug){
                ch = (char)std::tolower((unsigned char)ch);
            }
            ret.add(EnumEntry{c, slug, name});
        }
        return ret;
    }();
    return database;
}


const RngStatsDatabase& bdsp_rng_stats(){
    static const RngStatsDatabase database("PokemonBDSP/Rng/BaseStats.json");
    return database;
}

const RngStats& bdsp_species_stats(const std::string& slug){
    const RngStats* stats = bdsp_rng_stats().get_nothrow(slug);
    if (stats == nullptr){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "No species data for " + slug + ".");
    }
    return *stats;
}

const EncountersDatabase& bdsp_encounters(BdspGameVersion version){
    static const EncountersDatabase BD("PokemonBDSP/Rng/EncounterSlotsBD.json");
    static const EncountersDatabase SP("PokemonBDSP/Rng/EncounterSlotsSP.json");
    return version == BdspGameVersion::BrilliantDiamond ? BD : SP;
}

const std::vector<EncounterSlot>* find_encounter_slots(
    BdspGameVersion version, const std::string& type, const std::string& location
){
    const auto* locations = bdsp_encounters(version).get_nothrow(type);
    if (locations == nullptr){
        return nullptr;
    }
    auto iter = locations->find(location);
    return iter == locations->end() ? nullptr : &iter->second;
}

BdspWildArea make_wild_area(BdspEncounterType type, const std::vector<EncounterSlot>& slots){
    BdspWildArea area;
    area.type = type;
    for (const EncounterSlot& slot : slots){
        area.slots.emplace_back(BdspWildSlot{
            slot.species, slot.minlevel, slot.maxlevel,
            (uint8_t)bdsp_species_stats(slot.species).gender_threshold
        });
    }
    return area;
}


void add_species_entry(StringSelectDatabase& database, const std::string& species){
    if (database.search_index_by_slug(species) != (size_t)0 - 1){
        return;
    }
    std::string display = species;
    try{
        display = get_pokemon_name(species).display_name();
    }catch (...){}
    const SpriteDatabase::Sprite* sprite = PokemonSwSh::ALL_POKEMON_SPRITES().get_nothrow(species);
    database.add_entry(StringSelectEntry(species, display, sprite ? sprite->icon : ImageViewRGB32()));
}

StringSelectDatabase make_slot_species_database(const std::vector<EncounterSlot>* slots){
    StringSelectDatabase database;
    database.add_entry(StringSelectEntry(BDSP_SPECIES_ANY, "Any"));
    if (slots != nullptr){
        for (const EncounterSlot& slot : *slots){
            add_species_entry(database, slot.species);
        }
    }
    return database;
}


}
}
}
