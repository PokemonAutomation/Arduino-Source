/*  Multi-Console System Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_GameConsole_MultiConsoleSystemOption_H
#define PokemonAutomation_GameConsole_MultiConsoleSystemOption_H

#include "Common/Cpp/Containers/FixedLimitVector.h"
#include "GameConsole/MultiConsolePanel.h"
#include "ConsoleSystemOption.h"

namespace PokemonAutomation{
namespace GameConsole{


class MultiConsoleSystemOption{
public:
    static const size_t MAX_CONSOLES = 4;

public:
    virtual ~MultiConsoleSystemOption();

    //  Construct the multi-console option.
    MultiConsoleSystemOption(
        size_t min_consoles,
        size_t max_consoles,
        size_t consoles
    );

    void resize(size_t count){
        m_active_consoles = count;
    }

public:
    size_t min_consoles() const{ return m_min_consoles; }
    size_t max_consoles() const{ return m_max_consoles; }

    size_t active_consoles() const{ return m_active_consoles; }

    //  JSON cache for all consoles (active and inactive)
    JsonValue& get_json(size_t index){ return m_json_cache[index]; }
    const JsonValue& get_json(size_t index) const{ return m_json_cache[index]; }

public:
    virtual JsonValue to_json() const;
    virtual void load_json(const JsonValue& json);


private:
    const size_t m_min_consoles;
    const size_t m_max_consoles;
    size_t m_active_consoles;
    FixedLimitVector<JsonValue> m_json_cache;
};




}
}
#endif
