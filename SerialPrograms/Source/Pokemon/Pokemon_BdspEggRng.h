/*  BDSP Egg RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Pokemon_BdspEggRng_H
#define PokemonAutomation_Pokemon_BdspEggRng_H

#include <stdint.h>
#include <array>
#include <functional>
#include <vector>
#include "Pokemon_BdspRng.h"

namespace PokemonAutomation{
    class Cancellable;
namespace Pokemon{


enum class BdspEggParentKind : uint8_t{
    Male,
    Female,
    Genderless,
    Ditto,
};

struct BdspEggParent{
    BdspEggParentKind kind = BdspEggParentKind::Male;
    BdspIVs ivs;
    uint8_t ability = 0;    //  0 or 1, or 2 for the hidden ability
    uint8_t nature = 0;     //  game index, as bdsp_nature_name()
    bool everstone = false;
    bool destiny_knot = false;
};

struct BdspDaycare{
    std::array<BdspEggParent, 2> parents;   //  order matters
    uint8_t compatibility = 50;
    uint8_t gender_ratio = 127;
    bool species_from_gender = false;       //  Nidoran and Volbeat/Illumise

    bool masuda = false;
    bool shiny_charm = false;

    uint8_t pid_rolls() const;

    size_t ability_parent() const;
};


//  Where each IV came from.
enum class BdspEggIvSource : uint8_t{
    Random = 0,
    Parent0 = 1,
    Parent1 = 2,
};

struct BdspEggResult{
    uint32_t seed = 0;
    std::array<BdspEggIvSource, 6> iv_sources{};

    //  pid and shiny are only set when pid_known is true.
    //  height and weight are not set here.
    bool pid_known = false;
    BdspPokemonResult pokemon;
};

struct BdspEggPickupResult{
    bool pid_rolled = false;    //  pid and shininess are only set when this is true
    uint32_t pid = 0;
    BdspShiny shiny = BdspShiny::None;
    uint8_t height = 0;
    uint8_t weight = 0;
};


//  The egg check, from the main RNG. Returns false if no egg is made.
bool bdsp_egg_check(Xorshift128 rng, uint8_t compatibility, uint32_t& seed);

//  The egg made from a seed.
BdspEggResult bdsp_generate_egg_from_seed(uint32_t seed, const BdspDaycare& daycare, uint16_t tsv);

//  The egg check and the egg together. Returns false if no egg is made.
bool bdsp_generate_egg(
    Xorshift128 rng, const BdspDaycare& daycare, uint16_t tsv,
    BdspEggResult& egg
);

//  The values the main RNG decides when the egg is picked up.
BdspEggPickupResult bdsp_generate_egg_pickup(Xorshift128 rng, bool pid_rolled, uint16_t tsv);

//  Copy the pickup values into the egg.
void bdsp_apply_egg_pickup(BdspEggResult& egg, const BdspEggPickupResult& pickup);


struct BdspEggHit{
    uint64_t advances = 0;
    Xorshift128State state;
    BdspEggResult result;
};

class BdspEggSearcher{
public:
    BdspEggSearcher(const Xorshift128State& base_state, BdspDaycare daycare, uint16_t tsv);

    const BdspDaycare& daycare() const{ return m_daycare; }

    //  Returns false if no egg is made at this advance.
    bool generate(uint64_t advances, BdspEggResult& egg) const;

    //  Only advances that make an egg are passed to accept().
    std::vector<BdspEggHit> scan(
        uint64_t min_advances, uint64_t max_advances,
        const std::function<bool(const BdspEggResult&)>& accept,
        size_t max_hits = 0,    //  stop after this many, 0 for no limit
        Cancellable* cancellable = nullptr
    ) const;

private:
    Xorshift128State m_base_state;
    BdspDaycare m_daycare;
    uint16_t m_tsv;
};


struct BdspEggPickupHit{
    uint64_t advances = 0;
    Xorshift128State state;
    BdspEggPickupResult result;
};

class BdspEggPickupSearcher{
public:
    BdspEggPickupSearcher(const Xorshift128State& base_state, bool pid_rolled, uint16_t tsv);

    BdspEggPickupResult generate(uint64_t advances) const;

    std::vector<BdspEggPickupHit> scan(
        uint64_t min_advances, uint64_t max_advances,
        const std::function<bool(const BdspEggPickupResult&)>& accept,
        size_t max_hits = 0,    //  stop after this many, 0 for no limit
        Cancellable* cancellable = nullptr
    ) const;

private:
    Xorshift128State m_base_state;
    bool m_pid_rolled;
    uint16_t m_tsv;
};


}
}
#endif
