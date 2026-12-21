/*  BDSP RNG Calibration
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <map>
#include <vector>
#include "PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP_RngCalibration.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


NatureAdjustment bdsp_nature_adjustment(uint8_t nature, size_t stat_index){
    if (nature >= 25 || stat_index >= 5){
        return NatureAdjustment::NEUTRAL;
    }
    size_t raised = nature / 5;
    size_t lowered = nature % 5;
    if (raised == lowered){
        //  Hardy, Docile, Serious, Bashful, Quirky.
        return NatureAdjustment::NEUTRAL;
    }
    if (stat_index == raised){
        return NatureAdjustment::POSITIVE;
    }
    if (stat_index == lowered){
        return NatureAdjustment::NEGATIVE;
    }
    return NatureAdjustment::NEUTRAL;
}


//  The nature index orders stats [Atk, Def, Spe, SpA, SpD];
static const size_t NATURE_INDEX_ATTACK  = 0;
static const size_t NATURE_INDEX_DEFENSE = 1;
static const size_t NATURE_INDEX_SPEED   = 2;
static const size_t NATURE_INDEX_SPATK   = 3;
static const size_t NATURE_INDEX_SPDEF   = 4;


StatReads bdsp_expected_stats(
    const BdspPokemonResult& generated,
    const BaseStats& base_stats,
    uint8_t level
){
    StatReads ret;
    ret.hp = (int16_t)calc_stats_hp(base_stats.hp, level, generated.ivs.hp, 0);
    ret.attack = (int16_t)calc_stats_nonhp(
        base_stats.attack, level, generated.ivs.attack, 0,
        bdsp_nature_adjustment(generated.nature, NATURE_INDEX_ATTACK)
    );
    ret.defense = (int16_t)calc_stats_nonhp(
        base_stats.defense, level, generated.ivs.defense, 0,
        bdsp_nature_adjustment(generated.nature, NATURE_INDEX_DEFENSE)
    );
    ret.spatk = (int16_t)calc_stats_nonhp(
        base_stats.spatk, level, generated.ivs.spatk, 0,
        bdsp_nature_adjustment(generated.nature, NATURE_INDEX_SPATK)
    );
    ret.spdef = (int16_t)calc_stats_nonhp(
        base_stats.spdef, level, generated.ivs.spdef, 0,
        bdsp_nature_adjustment(generated.nature, NATURE_INDEX_SPDEF)
    );
    ret.speed = (int16_t)calc_stats_nonhp(
        base_stats.speed, level, generated.ivs.speed, 0,
        bdsp_nature_adjustment(generated.nature, NATURE_INDEX_SPEED)
    );
    return ret;
}


BdspHitIdentification identify_wild_hit_advance(
    const Xorshift128State& state,
    const BdspWildArea& area,
    const BdspLead& lead,
    const RngStatsDatabase& species,
    uint64_t intended_advance,
    uint64_t radius,
    const BdspObservedPokemon& observed
){
    BdspHitIdentification ret;
    uint64_t first = intended_advance > radius ? intended_advance - radius : 0;
    uint64_t last = intended_advance + radius;
    BdspWildSearcher searcher(state, area, 0, lead);
    std::vector<BdspWildHit> matches = searcher.scan(
        first, last,
        [&](const BdspWildResult& candidate){
            const RngStats* stats = species.get_nothrow(area.slots[candidate.slot].species);
            if (stats == nullptr){
                return false;
            }
            BdspObservedPokemon expected = observed;
            expected.base_stats = stats->base_stats;
            expected.level = candidate.pokemon.level;
            return consistent_with(candidate.pokemon, expected);
        }
    );
    ret.candidates = matches.size();
    if (ret.candidates == 0){
        ret.failure_reason = "no advance within " + std::to_string(radius)
            + " of " + std::to_string(intended_advance)
            + " produces that Pokemon. Either the recovered state was wrong, or the press "
            "missed by more than the search covered.";
        return ret;
    }
    if (ret.candidates > 1){
        ret.failure_reason = std::to_string(ret.candidates)
            + " advances fit what was read (";
        for (size_t c = 0; c < matches.size(); c++){
            ret.failure_reason += (c == 0 ? "" : ", ") + std::to_string(matches[c].advances);
        }
        ret.failure_reason += "), so which one was hit cannot be told apart here.";
        return ret;
    }
    ret.success = true;
    ret.advance = matches[0].advances;
    ret.offset = (int64_t)ret.advance - (int64_t)intended_advance;
    return ret;
}


BdspStaticTemplate fishing_reel_template(const RngStatsDatabase& species, const std::string& slug){
    BdspStaticTemplate tmpl;
    tmpl.species = slug;
    tmpl.guaranteed_ivs = 0;
    tmpl.ability_kind = 3;
    const RngStats* stats = species.get_nothrow(slug);
    tmpl.gender_ratio = stats != nullptr ? (uint8_t)stats->gender_threshold : 255;
    return tmpl;
}

//  A species that may have been caught, and its possible levels.
struct FishingCandidate{
    std::string species;
    uint8_t min_level = 1;
    uint8_t max_level = 100;
};

static std::vector<FishingCandidate> fishing_candidates(const BdspWildArea& area, bool feebas){
    std::map<std::string, FishingCandidate> by_species;
    for (const BdspWildSlot& slot : area.slots){
        auto iter = by_species.find(slot.species);
        if (iter == by_species.end()){
            by_species[slot.species] = FishingCandidate{slot.species, slot.min_level, slot.max_level};
            continue;
        }
        iter->second.min_level = std::min(iter->second.min_level, slot.min_level);
        iter->second.max_level = std::max(iter->second.max_level, slot.max_level);
    }
    std::vector<FishingCandidate> ret;
    for (auto& item : by_species){
        ret.emplace_back(item.second);
    }
    //  Feebas has its own levels, the same for every rod.
    if (feebas && by_species.find(BDSP_FEEBAS) == by_species.end()){
        ret.emplace_back(FishingCandidate{BDSP_FEEBAS, 10, 20});
    }
    return ret;
}

std::vector<FishingStatsMatch> find_fishing_matches(
    const Xorshift128State& state,
    const BdspWildArea& area, bool feebas,
    const RngStatsDatabase& species,
    uint64_t first, uint64_t last,
    const BdspObservedPokemon& observed,
    uint8_t synchronize_nature
){
    std::vector<FishingStatsMatch> ret;
    for (const FishingCandidate& candidate : fishing_candidates(area, feebas)){
        const RngStats* stats = species.get_nothrow(candidate.species);
        if (stats == nullptr){
            continue;
        }
        BdspStaticSearcher searcher(
            state, fishing_reel_template(species, candidate.species), 0, synchronize_nature
        );
        for (uint16_t level = candidate.min_level; level <= candidate.max_level; level++){
            BdspObservedPokemon expected = observed;
            expected.base_stats = stats->base_stats;
            expected.level = (uint8_t)level;
            std::vector<BdspRngHit> hits = searcher.scan(
                first, last,
                [&](const BdspPokemonResult& result){ return consistent_with(result, expected); }
            );
            for (const BdspRngHit& hit : hits){
                ret.emplace_back(FishingStatsMatch{hit.advances, candidate.species, (uint8_t)level, hit.result});
            }
        }
    }
    std::sort(ret.begin(), ret.end(), [](const FishingStatsMatch& a, const FishingStatsMatch& b){
        return a.advance < b.advance;
    });
    return ret;
}


bool advances_between(
    const Xorshift128State& from,
    const Xorshift128State& to,
    uint64_t search_max,
    uint64_t& advances
){
    Xorshift128 rng(from);
    for (uint64_t c = 0; c <= search_max; c++){
        if (rng.state() == to){
            advances = c;
            return true;
        }
        rng.next();
    }
    return false;
}


//  A reading of -1 was not taken, so it rules nothing out.
static bool stat_fits(int16_t observed, int16_t expected){
    return observed < 0 || observed == expected;
}


bool consistent_with(
    const BdspPokemonResult& generated,
    const BdspObservedPokemon& observed
){
    if (observed.nature != NatureCheckerValue::UnableToDetect
        && bdsp_nature_to_checker_value(generated.nature) != observed.nature
    ){
        return false;
    }
    if (observed.gender_known && generated.gender != observed.gender){
        return false;
    }
    if (observed.shiny_known && (generated.shiny != BdspShiny::None) != observed.shiny){
        return false;
    }

    StatReads expected = bdsp_expected_stats(generated, observed.base_stats, observed.level);
    return stat_fits(observed.stats.hp,      expected.hp)
        && stat_fits(observed.stats.attack,  expected.attack)
        && stat_fits(observed.stats.defense, expected.defense)
        && stat_fits(observed.stats.spatk,   expected.spatk)
        && stat_fits(observed.stats.spdef,   expected.spdef)
        && stat_fits(observed.stats.speed,   expected.speed);
}


BdspHitIdentification identify_hit_advance(
    const Xorshift128State& state,
    const BdspStaticTemplate& tmpl,
    uint64_t intended_advance,
    uint64_t radius,
    const BdspObservedPokemon& observed,
    uint8_t synchronize_nature
){
    BdspHitIdentification ret;

    uint64_t first = intended_advance > radius ? intended_advance - radius : 0;
    uint64_t last = intended_advance + radius;

    BdspStaticSearcher searcher(state, tmpl, 0, synchronize_nature);

    std::vector<BdspRngHit> matches = searcher.scan(
        first, last,
        [&](const BdspPokemonResult& candidate){ return consistent_with(candidate, observed); }
    );
    ret.candidates = matches.size();

    if (ret.candidates == 0){
        ret.failure_reason = "no advance within " + std::to_string(radius)
            + " of " + std::to_string(intended_advance)
            + " produces that Pokemon. Either the recovered state was wrong, or the press "
            "missed by more than the search covered.";
        return ret;
    }
    if (ret.candidates > 1){
        ret.failure_reason = std::to_string(ret.candidates)
            + " advances fit what was read (";
        for (size_t c = 0; c < matches.size(); c++){
            ret.failure_reason += (c == 0 ? "" : ", ") + std::to_string(matches[c].advances);
        }
        ret.failure_reason += "), so which one was hit cannot be told apart here.";
        return ret;
    }

    ret.success = true;
    ret.advance = matches[0].advances;
    ret.offset = (int64_t)ret.advance - (int64_t)intended_advance;
    return ret;
}




}
}
}
