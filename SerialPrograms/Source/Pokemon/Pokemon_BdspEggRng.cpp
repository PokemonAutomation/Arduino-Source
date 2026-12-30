/*  BDSP Egg RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <utility>
#include "Common/Cpp/CancellableScope.h"
#include "Pokemon_BdspEggRng.h"

namespace PokemonAutomation{
namespace Pokemon{


const uint64_t EGG_CANCEL_CHECK_INTERVAL = 65536;


uint8_t BdspDaycare::pid_rolls() const{
    uint8_t rolls = 0;
    if (masuda){
        rolls += 6;
    }
    if (shiny_charm){
        rolls += 2;
    }
    return rolls;
}

size_t BdspDaycare::ability_parent() const{
    if (parents[1].kind == BdspEggParentKind::Ditto){
        return 0;
    }
    if (parents[0].kind == BdspEggParentKind::Ditto){
        return 1;
    }
    return parents[0].kind == BdspEggParentKind::Female ? 0 : 1;
}


bool bdsp_egg_check(Xorshift128 rng, uint8_t compatibility, uint32_t& seed){
    if (bdsp_gen_transform(rng.next()) % 100 >= compatibility){
        return false;
    }
    seed = bdsp_gen_transform(rng.next());
    return true;
}


BdspEggResult bdsp_generate_egg_from_seed(uint32_t seed, const BdspDaycare& daycare, uint16_t tsv){
    BdspEggResult egg;
    egg.seed = seed;
    BdspPokemonResult& pokemon = egg.pokemon;
    pokemon.level = 1;

    //  The seed is a signed 32-bit number, widened to 64 bits.
    XoroshiroBDSP rng((uint64_t)(int64_t)(int32_t)seed);

    if (daycare.species_from_gender){
        pokemon.gender = rng.next_uint(2) == 0 ? BdspGender::Male : BdspGender::Female;
    }else{
        switch (daycare.gender_ratio){
        case 255:
            pokemon.gender = BdspGender::Genderless;
            break;
        case 254:
            pokemon.gender = BdspGender::Female;
            break;
        case 0:
            pokemon.gender = BdspGender::Male;
            break;
        default:
            pokemon.gender = rng.next_uint(252) + 1 < daycare.gender_ratio
                ? BdspGender::Female
                : BdspGender::Male;
            break;
        }
    }

    //  The nature is always rolled, even when an Everstone replaces it.
    pokemon.nature = (uint8_t)rng.next_uint(25);
    const BdspEggParent& parent0 = daycare.parents[0];
    const BdspEggParent& parent1 = daycare.parents[1];
    if (parent0.everstone && parent1.everstone){
        pokemon.nature = daycare.parents[rng.next_uint(2)].nature;
    }else if (parent0.everstone){
        pokemon.nature = parent0.nature;
    }else if (parent1.everstone){
        pokemon.nature = parent1.nature;
    }

    uint32_t ability_roll = rng.next_uint(100);
    switch (daycare.parents[daycare.ability_parent()].ability){
    case 2:
        pokemon.ability = ability_roll < 20 ? 0 : ability_roll < 40 ? 1 : 2;
        break;
    case 1:
        pokemon.ability = ability_roll < 20 ? 0 : 1;
        break;
    default:
        pokemon.ability = ability_roll < 80 ? 0 : 1;
        break;
    }

    //  Pick which IVs are inherited, and from which parent.
    //  A stat that was already picked is rolled again.
    size_t inherit_count = parent0.destiny_knot || parent1.destiny_knot ? 5 : 3;
    egg.iv_sources.fill(BdspEggIvSource::Random);
    for (size_t c = 0; c < inherit_count;){
        uint32_t index = rng.next_uint(6);
        if (egg.iv_sources[index] == BdspEggIvSource::Random){
            egg.iv_sources[index] = (BdspEggIvSource)(rng.next_uint(2) + 1);
            c++;
        }
    }

    //  Every IV is rolled, then the inherited ones are replaced.
    for (size_t c = 0; c < 6; c++){
        uint8_t iv = (uint8_t)rng.next_uint(32);
        switch (egg.iv_sources[c]){
        case BdspEggIvSource::Random:
            break;
        case BdspEggIvSource::Parent0:
            iv = parent0.ivs[c];
            break;
        case BdspEggIvSource::Parent1:
            iv = parent1.ivs[c];
            break;
        }
        pokemon.ivs[c] = iv;
    }

    pokemon.ec = rng.next_uint(0xffffffff);

    //  Each roll makes a new PID, stopping early on a shiny one.
    uint8_t pid_rolls = daycare.pid_rolls();
    egg.pid_known = pid_rolls > 0;
    for (uint8_t c = 0; c < pid_rolls; c++){
        pokemon.pid = rng.next_uint(0xffffffff);
        if (bdsp_is_shiny(pokemon.pid, tsv)){
            break;
        }
    }
    if (egg.pid_known){
        pokemon.shiny = bdsp_get_shiny(pokemon.pid, tsv);
    }

    return egg;
}


bool bdsp_generate_egg(
    Xorshift128 rng, const BdspDaycare& daycare, uint16_t tsv,
    BdspEggResult& egg
){
    uint32_t seed;
    if (!bdsp_egg_check(rng, daycare.compatibility, seed)){
        return false;
    }
    egg = bdsp_generate_egg_from_seed(seed, daycare, tsv);
    return true;
}


BdspEggPickupResult bdsp_generate_egg_pickup(Xorshift128 rng, bool pid_rolled, uint16_t tsv){
    BdspEggPickupResult result;
    result.pid_rolled = pid_rolled;
    if (pid_rolled){
        result.pid = bdsp_gen_transform(rng.next());
        result.shiny = bdsp_get_shiny(result.pid, tsv);
    }
    result.height = (uint8_t)(bdsp_gen_transform(rng.next()) % 129);
    result.height += (uint8_t)(bdsp_gen_transform(rng.next()) % 128);
    result.weight = (uint8_t)(bdsp_gen_transform(rng.next()) % 129);
    result.weight += (uint8_t)(bdsp_gen_transform(rng.next()) % 128);
    return result;
}

void bdsp_apply_egg_pickup(BdspEggResult& egg, const BdspEggPickupResult& pickup){
    if (pickup.pid_rolled){
        egg.pokemon.pid = pickup.pid;
        egg.pokemon.shiny = pickup.shiny;
        egg.pid_known = true;
    }
    egg.pokemon.height = pickup.height;
    egg.pokemon.weight = pickup.weight;
}



BdspEggSearcher::BdspEggSearcher(const Xorshift128State& base_state, BdspDaycare daycare, uint16_t tsv)
    : m_base_state(base_state)
    , m_daycare(std::move(daycare))
    , m_tsv(tsv)
{}

bool BdspEggSearcher::generate(uint64_t advances, BdspEggResult& egg) const{
    Xorshift128 rng(m_base_state);
    rng.advance(advances);
    return bdsp_generate_egg(rng, m_daycare, m_tsv, egg);
}

std::vector<BdspEggHit> BdspEggSearcher::scan(
    uint64_t min_advances, uint64_t max_advances,
    const std::function<bool(const BdspEggResult&)>& accept,
    size_t max_hits,
    Cancellable* cancellable
) const{
    std::vector<BdspEggHit> hits;
    if (min_advances > max_advances){
        return hits;
    }

    Xorshift128 rng(m_base_state);
    rng.advance(min_advances);

    for (uint64_t advances = min_advances; advances <= max_advances; advances++, rng.next()){
        if (cancellable != nullptr && (advances % EGG_CANCEL_CHECK_INTERVAL) == 0){
            cancellable->throw_if_cancelled();
        }
        BdspEggResult egg;
        if (!bdsp_generate_egg(rng, m_daycare, m_tsv, egg) || !accept(egg)){
            continue;
        }
        hits.emplace_back(BdspEggHit{advances, rng.state(), egg});
        if (max_hits != 0 && hits.size() >= max_hits){
            return hits;
        }
    }
    return hits;
}



BdspEggPickupSearcher::BdspEggPickupSearcher(const Xorshift128State& base_state, bool pid_rolled, uint16_t tsv)
    : m_base_state(base_state)
    , m_pid_rolled(pid_rolled)
    , m_tsv(tsv)
{}

BdspEggPickupResult BdspEggPickupSearcher::generate(uint64_t advances) const{
    Xorshift128 rng(m_base_state);
    rng.advance(advances);
    return bdsp_generate_egg_pickup(rng, m_pid_rolled, m_tsv);
}

std::vector<BdspEggPickupHit> BdspEggPickupSearcher::scan(
    uint64_t min_advances, uint64_t max_advances,
    const std::function<bool(const BdspEggPickupResult&)>& accept,
    size_t max_hits,
    Cancellable* cancellable
) const{
    std::vector<BdspEggPickupHit> hits;
    if (min_advances > max_advances){
        return hits;
    }

    Xorshift128 rng(m_base_state);
    rng.advance(min_advances);

    for (uint64_t advances = min_advances; advances <= max_advances; advances++, rng.next()){
        if (cancellable != nullptr && (advances % EGG_CANCEL_CHECK_INTERVAL) == 0){
            cancellable->throw_if_cancelled();
        }
        BdspEggPickupResult result = bdsp_generate_egg_pickup(rng, m_pid_rolled, m_tsv);
        if (!accept(result)){
            continue;
        }
        hits.emplace_back(BdspEggPickupHit{advances, rng.state(), result});
        if (max_hits != 0 && hits.size() >= max_hits){
            return hits;
        }
    }
    return hits;
}



}
}
