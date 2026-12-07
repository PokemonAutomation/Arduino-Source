/*  Unique Names
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "UniqueNames.h"

namespace PokemonAutomation{


void UniqueNames::register_name(std::string_view name){
    m_used.emplace(name);
}

std::string UniqueNames::make(const std::string& base){
    std::string name = base;
    for (int c = 2; m_used.contains(name); c++){
        name = base + "_" + std::to_string(c);
    }
    m_used.insert(name);
    return name;
}


}
