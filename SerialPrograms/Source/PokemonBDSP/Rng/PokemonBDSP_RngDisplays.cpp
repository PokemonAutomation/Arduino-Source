/*  BDSP RNG Displays
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */
#include "Common/Cpp/PrettyPrint.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Resources/Pokemon_PokemonNames.h"
#include "PokemonBDSP_RngDisplays.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


const char* const NOT_SET = "-";


std::string BdspTargetInfo::to_string(const std::string& separator) const{
    const PokemonNames* name = get_pokemon_name_nothrow(species);
    std::string ret = name != nullptr ? name->display_name() : species;
    if (level != 0){
        ret += " Lv " + std::to_string(level);
    }
    if (shiny_known){
        ret += separator + bdsp_shiny_name(pokemon.shiny);
    }
    if (pokemon.gender != BdspGender::Genderless){
        ret += separator + (pokemon.gender == BdspGender::Male ? UNICODE_MALE : UNICODE_FEMALE);
    }
    ret += separator + "Nature: " + bdsp_nature_name(pokemon.nature);
    ret += separator + (pokemon.ability == 2
        ? std::string("Hidden Ability")
        : "Ability " + std::to_string(pokemon.ability + 1));
    ret += separator + "IVs: " + pokemon.ivs.to_string();
    if (size_known){
        ret += separator + "Height: " + std::to_string(pokemon.height);
        ret += separator + "Weight: " + std::to_string(pokemon.weight);
    }
    return ret;
}


static std::string duration_to_string(double seconds){
    if (!(seconds >= 0.0)){
        return NOT_SET;
    }
    uint64_t total = (uint64_t)(seconds + 0.5);
    if (total < 60){
        return std::to_string(total) + "s";
    }
    return std::to_string(total / 60) + "m " + std::to_string(total % 60) + "s";
}

RngStateDisplay::RngStateDisplay()
    : GroupOption("RNG State", LockMode::READ_ONLY)
    , state(false, "<b>State:</b>", LockMode::READ_ONLY, NOT_SET, "")
    , pokefinder_seeds(false, "<b>PokeFinder Seeds:</b>", LockMode::READ_ONLY, NOT_SET, "")
    , advances(false, "<b>Last Recorded Advance:</b>", LockMode::READ_ONLY, NOT_SET, "")
{
    PA_ADD_STATIC(state);
    PA_ADD_STATIC(pokefinder_seeds);
    PA_ADD_STATIC(advances);
}

void RngStateDisplay::set_state(const Xorshift128State& value, uint64_t advance_count){
    state.set(value.to_string());

    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    xorshift128_state_to_seed_pair(value, seed0, seed1);
    m_seeds = tostr_hex_padded(16, seed0) + " / " + tostr_hex_padded(16, seed1);
    pokefinder_seeds.set(m_seeds);

    m_offset = 0;
    set_advances(advance_count);
}
void RngStateDisplay::set_advances(uint64_t advance_count){
    advances.set(tostr_u_commas((int64_t)from_first_state(advance_count)));
}
void RngStateDisplay::rebase(uint64_t new_base){
    m_offset += new_base;
}

std::vector<std::pair<std::string, std::string>> RngStateDisplay::notification_fields(uint64_t advance) const{
    return {
        {"Seeds", m_seeds.empty() ? std::string(NOT_SET) : m_seeds},
        {"Advance", std::to_string(from_first_state(advance))},
    };
}

void RngStateDisplay::reset(){
    state.set(NOT_SET);
    pokefinder_seeds.set(NOT_SET);
    advances.set(NOT_SET);
    m_seeds.clear();
    m_offset = 0;
}



BlinkCollectionDisplay::BlinkCollectionDisplay(bool blinks_only)
    : GroupOption("Blink Collection", LockMode::READ_ONLY)
    , progress(false, "<b>Blinks:</b>", LockMode::READ_ONLY, NOT_SET, "")
{
    PA_ADD_STATIC(progress);
}

void BlinkCollectionDisplay::set_progress(size_t collected, size_t wanted){
    progress.set(std::to_string(collected) + " / " + std::to_string(wanted));
}
void BlinkCollectionDisplay::set_note(const std::string& text){
    progress.set(text);
}

void BlinkCollectionDisplay::reset(){
    progress.set(NOT_SET);
}


RngTargetDisplay::RngTargetDisplay()
    : GroupOption("Target", LockMode::READ_ONLY)
    , target_advance(false, "<b>Target Advance:</b>", LockMode::READ_ONLY, NOT_SET, "")
    , details(false, "<b>Details:</b>", LockMode::READ_ONLY, NOT_SET, "")
    , correction(false, "<b>Advances Correction:</b>", LockMode::READ_ONLY, NOT_SET, "")
{
    PA_ADD_STATIC(target_advance);
    PA_ADD_STATIC(details);
    PA_ADD_STATIC(correction);
}


void RngTargetDisplay::set_target(const BdspTargetInfo& target, uint64_t advance_count){
    target_advance.set(tostr_u_commas((int64_t)advance_count));
    details.set(target.to_string());
}

void RngTargetDisplay::set_note(const std::string& reason){
    target_advance.set("—");
    details.set(reason);
}
void RngTargetDisplay::set_correction(int64_t advances){
    correction.set(std::to_string(advances) + " advance(s)");
}
void RngTargetDisplay::reset(){
    target_advance.set(NOT_SET);
    details.set(NOT_SET);
}




}
}
}
