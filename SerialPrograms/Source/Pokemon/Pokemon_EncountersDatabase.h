/*  Encounters Database
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_EncountersDatabase_H
#define PokemonAutomation_Pokemon_EncountersDatabase_H

#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace PokemonAutomation{
namespace Pokemon{


//  One wild slot: its species and level range. Loaded from the EncounterSlots*.json
//  resources, which have the form {encounter type: {location: [slots]}}.
struct EncounterSlot{
    std::string species;
    uint8_t minlevel;
    uint8_t maxlevel;
};

class EncountersDatabase{
public:
    EncountersDatabase(const char* json_path);
    const std::map<std::string, std::vector<EncounterSlot>>& get_throw(const std::string& slug) const;
    const std::map<std::string, std::vector<EncounterSlot>>* get_nothrow(const std::string& slug) const;

public:
    using const_iterator = std::map<std::string, std::map<std::string, std::vector<EncounterSlot>>>::const_iterator;
    using       iterator = std::map<std::string, std::map<std::string, std::vector<EncounterSlot>>>::iterator;

    const_iterator cbegin   () const{ return m_database.cbegin(); }
    const_iterator begin    () const{ return m_database.begin(); }
          iterator begin    (){ return m_database.begin(); }
    const_iterator cend   () const{ return m_database.cend(); }
    const_iterator end    () const{ return m_database.end(); }
          iterator end    (){ return m_database.end(); }

private:
    std::map<std::string, std::map<std::string, std::vector<EncounterSlot>>> m_database;
};



}
}
#endif
