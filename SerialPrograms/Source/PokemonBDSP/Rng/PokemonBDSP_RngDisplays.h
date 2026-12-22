/*  BDSP RNG Displays
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngDisplays_H
#define PokemonAutomation_PokemonBDSP_RngDisplays_H

#include <stdint.h>
#include <string>
#include <utility>
#include <vector>
#include "Common/Cpp/Options/GroupOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP_BlinkModel.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  A target, or the Pokemon that was made, as shown in the logs, the Target panel and notifications.
struct BdspPokemonDetails{
    BdspPokemonDetails() = default;
    BdspPokemonDetails(std::string p_species, const Pokemon::BdspPokemonResult& p_pokemon)
        : species(std::move(p_species))
        , pokemon(p_pokemon)
    {}

    std::string species;        //  slug
    Pokemon::BdspPokemonResult pokemon;
    uint8_t level = 0;          //  0 to leave it out
    //  Whether "pokemon" has these set. They are left out if not.
    bool shiny_known = true;
    bool size_known = true;     //  height and weight
    //  Added in parentheses when the target is logged, if not empty.
    std::string log_note;

    //  Genderless species have no gender in the list.
    std::string to_string(const std::string& separator = ", ") const;
};


//  Shows the first state found, and counts every advance from it.
//  When the program moves on to a later state, rebase() keeps the count going from the first state.
//  It also keeps the first state's seeds and how far the program's current state is past it.
//  So, from_first_state() and notification_fields() can change any advance the program counts
//  into a count from the first state.
class RngStateDisplay : public GroupOption{
public:
    RngStateDisplay();

    //  A newly found state. Advances are counted from it from now on.
    void set_state(const Pokemon::Xorshift128State& state, uint64_t advances);
    //  Pass "advances" as the program counts it. It is shown counted from the first state.
    void set_advances(uint64_t advances);
    //  The program's current state is now "new_base" advances past the one before.
    void rebase(uint64_t new_base);

    //  Change an advance as the program counts it to a count from the first state.
    uint64_t from_first_state(uint64_t advance) const{ return m_offset + advance; }
    
    //  The first state's seeds.
    const std::string& seeds() const{ return m_seeds; }
    //  For a notification: the first state's seeds,
    //  and the advance counted from that state.
    //  Pass "advance" as the program counts it.
    std::vector<std::pair<std::string, std::string>> notification_fields(uint64_t advance) const;

    void reset();

public:
    StringOption state;
    StringOption pokefinder_seeds;
    StringOption advances;

private:
    std::string m_seeds;
    uint64_t m_offset = 0;
};


//  Progress through a blink capture.
class BlinkCollectionDisplay : public GroupOption{
public:
    BlinkCollectionDisplay();

    void set_progress(size_t collected, size_t wanted);
    void set_note(const std::string& text);

    void reset();

public:
    StringOption progress;
};


class RngTargetDisplay : public GroupOption{
public:
    RngTargetDisplay();

    void set_target(const BdspPokemonDetails& target, uint64_t advances);
    void set_note(const std::string& reason);
    void set_correction(int64_t advances);

    //  Clears the target, but not the correction, which carries over between attempts.
    void reset();

public:
    StringOption target_advance;
    StringOption details;
    StringOption correction;
};


//  At the start of an attempt.
void reset_displays(
    BlinkCollectionDisplay& collection, RngStateDisplay& state, RngTargetDisplay& target
);


}
}
}
#endif
