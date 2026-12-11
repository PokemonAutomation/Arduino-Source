/*  RNG Stats Database
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_RngStatsDatabase_H
#define PokemonAutomation_Pokemon_RngStatsDatabase_H

#include <stdint.h>
#include <map>
#include <string>
#include <vector>
#include "Pokemon_StatsCalculation.h"

namespace PokemonAutomation{
namespace Pokemon{


//  Per species: base stats, the gender byte (what it means depends on the game), and
//  ability names by slot. Loaded from the BaseStats.json resources.
struct RngStats{
    BaseStats base_stats;
    int16_t gender_threshold;
    std::vector<std::string> abilities;
};

class RngStatsDatabase{
public:
    //  max_abilities: the most ability slots a species may have. Gen 3 games have 2.
    RngStatsDatabase(const char* json_path, size_t max_abilities = 3);

    const RngStats& get_throw(const std::string& slug) const;
    const RngStats* get_nothrow(const std::string& slug) const;

public:
    using const_iterator = std::map<std::string, RngStats>::const_iterator;
    using       iterator = std::map<std::string, RngStats>::iterator;

    const_iterator cbegin   () const{ return m_database.cbegin(); }
    const_iterator begin    () const{ return m_database.begin(); }
          iterator begin    (){ return m_database.begin(); }
    const_iterator cend   () const{ return m_database.cend(); }
    const_iterator end    () const{ return m_database.end(); }
          iterator end    (){ return m_database.end(); }

private:
    std::map<std::string, RngStats> m_database;
};



}
}
#endif
