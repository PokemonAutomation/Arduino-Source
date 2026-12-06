/*  BDSP Static Encounter RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <deque>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "GameConsole/Framework/ConsoleSystemSession.h"
#include "CommonTools/Async/InferenceSession.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkScenes.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP_AdvanceClock.h"
#include "PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_BlinkSeedFinder.h"
#include "PokemonBDSP_RngScripts.h"
#include "PokemonBDSP_StateReidentifier.h"
#include "PokemonBDSP_StaticEncounterRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  The tick the bedroom recordings measured. Used only if too few blinks have
//  arrived to fit one.
const double MEASURED_TICK_SECONDS = 1.0197;

//  Blinks to collect before the first re-identification attempt.
const size_t REIDENTIFY_MIN_BLINKS = 8;

//  Re-identification attempts that find no fit at all before the oldest
//  blinks are dropped, in case one of them was misread.
const size_t REIDENTIFY_FAILURES_BEFORE_TRIM = 3;

const Seconds REIDENTIFY_TIMEOUT = std::chrono::seconds(1200);

//  Extra time left before the press so a re-anchor and the turn both fit.
const double SAFETY_SECONDS = 0.5;

//  How long the joystick is tapped to turn on the spot, and how long the turn
//  animation is given before A is pressed.
const Milliseconds TURN_TAP = 60ms;
const Milliseconds TURN_SETTLE = 400ms;

const size_t NATURE_COUNT = 25;
const size_t NATURE_NONE = 25;

const size_t ABILITY_RANDOM = 3;
const size_t ABILITY_HIDDEN = 2;


static IntegerEnumDropdownDatabase make_nature_database(const std::string& none_label){
    IntegerEnumDropdownDatabase database;
    database.add(NATURE_NONE, "none", none_label);
    for (size_t c = 0; c < NATURE_COUNT; c++){
        std::string name = bdsp_nature_name((uint8_t)c);
        std::string slug = name;
        for (char& ch : slug){
            ch = (char)std::tolower((unsigned char)ch);
        }
        database.add(c, slug, name);
    }
    return database;
}

//  BDSP static encounters, from PokeFinder's encounter tables
//  (Admiral-Fish/EncounterTableGenerator, Gen8/encounters.json). PokeFinder
//  leaves gender to each species' ratio, so that column comes from the
//  species data instead.
struct EncounterPreset{
    const char* slug;
    const char* display;
    uint8_t level;
    uint8_t guaranteed_ivs;
    uint8_t ability_kind;   //  3 random, 2 hidden, 0/1 fixed
    uint8_t gender_ratio;
    bool shiny_locked;
    bool roamer;
    uint16_t press_delay;   //  advances from the final A to the encounter (0 if unknown)
    double hold_up_seconds; //  d-pad Up held after turning, before the A presses
    int8_t leadin_a_presses;    //  A presses before the timed A (-1: use the setting)
    uint8_t timed_a_presses;    //  A presses back to back at the timed moment (the first is the timed one)
    double mash_a_seconds;      //  press A every 0.4 s for this long at the start of the Up hold
    uint16_t sequence_start;    //  advances before the target that the sequence starts at (0: as late as it can)
    bool timeline;              //  Project_Xs timeline: the Pokemon appears at a cutscene A (sequence_start = buffer)
};
static const EncounterPreset ENCOUNTER_PRESETS[] = {
    {"drifloon", "Drifloon - Stationary", 22, 3, 3, 127, false, false, 0, 0, -1, 1, 0, 0, false},
    {"spiritomb", "Spiritomb - Stationary", 25, 0, 3, 127, false, false, 0, 0, -1, 1, 0, 0, false},
    {"rotom", "Rotom - Stationary", 15, 0, 3, 255, false, false, 89, 0, -1, 1, 0, 0, false},
    //  Roamer delays measured from caught advances:
    //  Mesprit 100 (catches at 99-101), Cresselia 102. Was 105 for both.
    {"mesprit", "Mesprit - Roamer", 50, 3, 3, 255, false, true, 100, 0, -1, 1, 0, 0, false},
    {"cresselia", "Cresselia - Roamer", 50, 3, 3, 254, false, true, 102, 0, -1, 1, 0, 0, false},
    {"uxie", "Uxie - Legend", 50, 3, 3, 255, false, false, 85, 0, -1, 1, 0, 0, false},
    {"azelf", "Azelf - Legend", 50, 3, 3, 255, false, false, 85, 0, -1, 1, 0, 0, false},
    {"dialga", "Dialga (BD) - Legend", 47, 3, 3, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"palkia", "Palkia (SP) - Legend", 47, 3, 3, 255, false, false, 85, 13.0, 0, 2, 0, 0, false},
    {"heatran", "Heatran - Legend", 70, 3, 3, 127, false, false, 84, 0, -1, 1, 0, 0, false},
    {"regigigas", "Regigigas - Snowpoint Temple", 70, 3, 3, 255, false, false, 85, 0, -1, 1, 0, 0, false},
    {"giratina", "Giratina - Legend", 70, 3, 3, 255, false, false, 85, 0, -1, 1, 0, 0, false},
    {"articuno", "Articuno (SP) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"zapdos", "Zapdos (SP) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"moltres", "Moltres (SP) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"raikou", "Raikou (BD) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"entei", "Entei (BD) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"suicune", "Suicune (BD) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"regirock", "Regirock - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"regice", "Regice - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"registeel", "Registeel - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"latias", "Latias - Ramanas Park", 70, 3, 3, 254, false, false, 84, 0, -1, 1, 0, 0, false},
    {"latios", "Latios - Ramanas Park", 70, 3, 3, 0, false, false, 84, 0, -1, 1, 0, 0, false},
    {"mewtwo", "Mewtwo - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"lugia", "Lugia (SP) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"hooh", "Ho-Oh (BD) - Ramanas Park", 70, 3, 2, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"kyogre", "Kyogre - Ramanas Park", 70, 3, 3, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"groudon", "Groudon - Ramanas Park", 70, 3, 3, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"rayquaza", "Rayquaza - Ramanas Park", 70, 3, 3, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"mew", "Mew - Mythical", 1, 3, 1, 255, true, false, 0, 0, -1, 1, 0, 0, false},
    {"jirachi", "Jirachi - Mythical", 5, 3, 1, 255, true, false, 0, 0, -1, 1, 0, 0, false},
    {"darkrai", "Darkrai - Mythical", 50, 3, 3, 255, false, false, 84, 0, -1, 1, 0, 0, false},
    {"shaymin", "Shaymin - Mythical", 30, 3, 3, 255, false, false, 0, 0, -1, 1, 0, 0, false},
    {"arceus", "Arceus - Mythical", 80, 3, 3, 255, false, false, 133, 0, 0, 1, 0, 227, true},
};
const size_t PRESET_CUSTOM = 0;

static IntegerEnumDropdownDatabase make_preset_database(){
    IntegerEnumDropdownDatabase database;
    database.add(PRESET_CUSTOM, "custom", "Custom (use the settings below)");
    size_t c = 1;
    for (const EncounterPreset& preset : ENCOUNTER_PRESETS){
        database.add(c++, preset.slug, preset.display);
    }
    return database;
}
static size_t preset_index(const char* slug){
    size_t c = 1;
    for (const EncounterPreset& preset : ENCOUNTER_PRESETS){
        if (std::string(preset.slug) == slug){
            return c;
        }
        c++;
    }
    return PRESET_CUSTOM;
}


static IntegerEnumDropdownDatabase make_ability_database(){
    IntegerEnumDropdownDatabase database;
    database.add(ABILITY_RANDOM, "random", "Random (either regular ability)");
    database.add(0, "first", "Always ability 1");
    database.add(1, "second", "Always ability 2");
    database.add(ABILITY_HIDDEN, "hidden", "Hidden ability");
    return database;
}

static const EnumDropdownDatabase<StaticEncounterRng::EyeSource>& eye_source_database(){
    static const EnumDropdownDatabase<StaticEncounterRng::EyeSource> database({
        {StaticEncounterRng::EyeSource::CAPTURE, "capture",
            "Capture it from the screen (works anywhere, e.g. Stark Mountain)"},
        {StaticEncounterRng::EyeSource::BEDROOM, "bedroom",
            "Stock bedroom image for the Player Model above"},
    });
    return database;
}

static const EnumDropdownDatabase<StaticEncounterRng::DexSwitch>& dex_switch_database(){
    static const EnumDropdownDatabase<StaticEncounterRng::DexSwitch> database({
        {StaticEncounterRng::DexSwitch::NONE, "none", "Nothing (already on the right Pokedex)"},
        {StaticEncounterRng::DexSwitch::L, "l", "L"},
        {StaticEncounterRng::DexSwitch::R, "r", "R"},
        {StaticEncounterRng::DexSwitch::ZL, "zl", "ZL"},
        {StaticEncounterRng::DexSwitch::ZR, "zr", "ZR"},
        {StaticEncounterRng::DexSwitch::PLUS, "plus", "+"},
        {StaticEncounterRng::DexSwitch::MINUS, "minus", "-"},
        {StaticEncounterRng::DexSwitch::Y, "y", "Y"},
        {StaticEncounterRng::DexSwitch::LEFT, "left", "Left"},
        {StaticEncounterRng::DexSwitch::RIGHT, "right", "Right"},
    });
    return database;
}

static const EnumDropdownDatabase<StaticEncounterRng::AntiFidget>& anti_fidget_database(){
    static const EnumDropdownDatabase<StaticEncounterRng::AntiFidget> database({
        {StaticEncounterRng::AntiFidget::CAMERA, "camera", "Flick the camera stick"},
        {StaticEncounterRng::AntiFidget::PLUS_LEFT, "plus-left", "Press + then Left (Underground tool)"},
        {StaticEncounterRng::AntiFidget::OFF, "off", "Nothing"},
    });
    return database;
}

static const EnumDropdownDatabase<StaticEncounterRng::ShinyWanted>& shiny_database(){
    static const EnumDropdownDatabase<StaticEncounterRng::ShinyWanted> database({
        {StaticEncounterRng::ShinyWanted::ANY,    "any",    "Any"},
        {StaticEncounterRng::ShinyWanted::SHINY,  "shiny",  "Shiny (star or square)"},
        {StaticEncounterRng::ShinyWanted::SQUARE, "square", "Square shiny only"},
    });
    return database;
}



//  IV calculator.

//  Base stats of each preset's species, in BdspIVs order:
//  HP, Attack, Defense, Sp. Atk, Sp. Def, Speed.
struct SpeciesBaseStats{
    const char* slug;
    uint8_t base[6];
};
static const SpeciesBaseStats SPECIES_BASE_STATS[] = {
    {"drifloon",  { 90,  50,  34,  60,  44,  70}},
    {"spiritomb", { 50,  92, 108,  92, 108,  35}},
    {"rotom",     { 50,  50,  77,  95,  77,  91}},
    {"mesprit",   { 80, 105, 105, 105, 105,  80}},
    {"cresselia", {120,  70, 120,  75, 130,  85}},
    {"uxie",      { 75,  75, 130,  75, 130,  95}},
    {"azelf",     { 75, 125,  70, 125,  70, 115}},
    {"dialga",    {100, 120, 120, 150, 100,  90}},
    {"palkia",    { 90, 120, 100, 150, 120, 100}},
    {"heatran",   { 91,  90, 106, 130, 106,  77}},
    {"regigigas", {110, 160, 110,  80, 110, 100}},
    {"giratina",  {150, 100, 120, 100, 120,  90}},
    {"articuno",  { 90,  85, 100,  95, 125,  85}},
    {"zapdos",    { 90,  90,  85, 125,  90, 100}},
    {"moltres",   { 90, 100,  90, 125,  85,  90}},
    {"raikou",    { 90,  85,  75, 115, 100, 115}},
    {"entei",     {115, 115,  85,  90,  75, 100}},
    {"suicune",   {100,  75, 115,  90, 115,  85}},
    {"regirock",  { 80, 100, 200,  50, 100,  50}},
    {"regice",    { 80,  50, 100, 100, 200,  50}},
    {"registeel", { 80,  75, 150,  75, 150,  50}},
    {"latias",    { 80,  80,  90, 110, 130, 110}},
    {"latios",    { 80,  90,  80, 130, 110, 110}},
    {"mewtwo",    {106, 110,  90, 154,  90, 130}},
    {"lugia",     {106,  90, 130,  90, 154, 110}},
    {"hooh",      {106, 130,  90, 110, 154,  90}},
    {"kyogre",    {100, 100,  90, 150, 140,  90}},
    {"groudon",   {100, 150, 140, 100,  90,  90}},
    {"rayquaza",  {105, 150,  90, 150,  90,  95}},
    {"mew",       {100, 100, 100, 100, 100, 100}},
    {"jirachi",   {100, 100, 100, 100, 100, 100}},
    {"darkrai",   { 70,  90,  90, 135,  90, 125}},
    {"shaymin",   {100, 100, 100, 100, 100, 100}},
    {"arceus",    {120, 120, 120, 120, 120, 120}},
};
static const uint8_t* species_base_stats(const char* slug){
    for (const SpeciesBaseStats& species : SPECIES_BASE_STATS){
        if (std::string(species.slug) == slug){
            return species.base;
        }
    }
    return nullptr;
}

static const char* const STAT_NAMES[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};

//  Nature index: raised stat = nature / 5, lowered = nature % 5, both in the
//  game's order Atk, Def, Spe, SpA, SpD. Mapped to BdspIVs order here.
static const size_t NATURE_STAT_TO_IV[5] = {1, 2, 5, 3, 4};

//  Characteristics go HP, Atk, Def, Spe, SpA, SpD (EC % 6 is where the tie
//  break starts); each stat has five, picked by its IV % 5.
static const size_t CHARACTERISTIC_STAT_TO_IV[6] = {0, 1, 2, 5, 3, 4};
static const char* const CHARACTERISTIC_NAMES[6][5] = {
    {"Loves to eat", "Takes plenty of siestas", "Nods off a lot", "Scatters things often", "Likes to relax"},
    {"Proud of its power", "Likes to thrash about", "A little quick tempered", "Likes to fight", "Quick tempered"},
    {"Sturdy body", "Capable of taking hits", "Highly persistent", "Good endurance", "Good perseverance"},
    {"Likes to run", "Alert to sounds", "Impetuous and silly", "Somewhat of a clown", "Quick to flee"},
    {"Highly curious", "Mischievous", "Thoroughly cunning", "Often lost in thought", "Very finicky"},
    {"Strong willed", "Somewhat vain", "Strongly defiant", "Hates to lose", "Somewhat stubborn"},
};
const size_t CHARACTERISTIC_NONE = 0;   //  else 1 + characteristic stat * 5 + IV % 5

static IntegerEnumDropdownDatabase make_characteristic_database(){
    IntegerEnumDropdownDatabase database;
    database.add(CHARACTERISTIC_NONE, "none", "Unknown");
    for (size_t stat = 0; stat < 6; stat++){
        for (size_t mod = 0; mod < 5; mod++){
            std::string name = CHARACTERISTIC_NAMES[stat][mod];
            std::string slug = name;
            for (char& ch : slug){
                ch = ch == ' ' ? '-' : (char)std::tolower((unsigned char)ch);
            }
            database.add(1 + stat * 5 + mod, slug, name);
        }
    }
    return database;
}
//  -1: lowered, 0: neutral, +1: raised.
static int nature_effect(uint8_t nature, size_t iv_index){
    size_t up = NATURE_STAT_TO_IV[nature / 5];
    size_t down = NATURE_STAT_TO_IV[nature % 5];
    if (up == down){
        return 0;
    }
    if (iv_index == up){
        return 1;
    }
    if (iv_index == down){
        return -1;
    }
    return 0;
}
//  With no EVs, as a freshly caught Pokemon.
static uint32_t calc_stat(size_t iv_index, uint32_t base, uint32_t iv, uint32_t level, int effect){
    uint32_t core = (2 * base + iv) * level / 100;
    if (iv_index == 0){
        return core + level + 10;
    }
    uint32_t stat = core + 5;
    if (effect > 0){
        stat = stat * 110 / 100;
    }else if (effect < 0){
        stat = stat * 90 / 100;
    }
    return stat;
}
//  The characteristic a spread shows: the highest IV, ties broken starting at
//  the stat EC % 6 names.
static size_t characteristic_of(const BdspIVs& ivs, uint32_t ec){
    uint8_t best = 0;
    for (size_t c = 0; c < 6; c++){
        best = std::max(best, ivs[c]);
    }
    size_t start = ec % 6;
    for (size_t k = 0; k < 6; k++){
        size_t stat = (start + k) % 6;
        if (ivs[CHARACTERISTIC_STAT_TO_IV[stat]] == best){
            return 1 + stat * 5 + best % 5;
        }
    }
    return CHARACTERISTIC_NONE;
}

struct IvRanges{
    uint32_t mask[6];   //  bit i set: IV i is possible
};
struct IvStatsAtLevel{
    uint8_t level;
    uint16_t stats[6];  //  0: not entered
};
//  nature NATURE_NONE: any nature. Each row narrows the ranges further.
static IvRanges compute_iv_ranges(
    const uint8_t* base, size_t nature,
    const std::vector<IvStatsAtLevel>& rows, size_t characteristic
){
    IvRanges ranges;
    for (size_t s = 0; s < 6; s++){
        ranges.mask[s] = 0xffffffff;
    }
    for (const IvStatsAtLevel& row : rows){
        for (size_t s = 0; s < 6; s++){
            if (base == nullptr || row.stats[s] == 0){
                continue;
            }
            uint32_t mask = 0;
            for (uint32_t iv = 0; iv < 32; iv++){
                bool fits = false;
                if (nature == NATURE_NONE){
                    for (int effect = -1; effect <= 1; effect++){
                        if (s == 0 && effect != 0){
                            continue;
                        }
                        if (calc_stat(s, base[s], iv, row.level, effect) == row.stats[s]){
                            fits = true;
                        }
                    }
                }else{
                    fits = calc_stat(s, base[s], iv, row.level, nature_effect((uint8_t)nature, s)) == row.stats[s];
                }
                if (fits){
                    mask |= 1u << iv;
                }
            }
            ranges.mask[s] &= mask;
        }
    }
    if (characteristic != CHARACTERISTIC_NONE){
        size_t named = CHARACTERISTIC_STAT_TO_IV[(characteristic - 1) / 5];
        uint32_t mod = (uint32_t)((characteristic - 1) % 5);
        //  The named stat holds the highest IV: at least every other stat's lowest.
        uint32_t floor_iv = 0;
        for (size_t s = 0; s < 6; s++){
            if (s == named || ranges.mask[s] == 0){
                continue;
            }
            uint32_t lowest = 0;
            while (!(ranges.mask[s] & (1u << lowest))){
                lowest++;
            }
            floor_iv = std::max(floor_iv, lowest);
        }
        uint32_t named_mask = 0;
        for (uint32_t iv = floor_iv; iv < 32; iv++){
            if ((ranges.mask[named] & (1u << iv)) && iv % 5 == mod){
                named_mask |= 1u << iv;
            }
        }
        ranges.mask[named] = named_mask;
        //  And no other stat can be above it.
        if (named_mask != 0){
            uint32_t highest = 31;
            while (!(named_mask & (1u << highest))){
                highest--;
            }
            uint32_t cap = highest == 31 ? 0xffffffff : ((1u << (highest + 1)) - 1);
            for (size_t s = 0; s < 6; s++){
                if (s != named){
                    ranges.mask[s] &= cap;
                }
            }
        }
    }
    return ranges;
}
static std::string mask_to_string(uint32_t mask){
    if (mask == 0){
        return "none";
    }
    if (mask == 0xffffffff){
        return "0-31";
    }
    std::string out;
    uint32_t iv = 0;
    while (iv < 32){
        if (!(mask & (1u << iv))){
            iv++;
            continue;
        }
        uint32_t end = iv;
        while (end + 1 < 32 && (mask & (1u << (end + 1)))){
            end++;
        }
        if (!out.empty()){
            out += ",";
        }
        out += end == iv ? std::to_string(iv) : std::to_string(iv) + "-" + std::to_string(end);
        iv = end + 1;
    }
    return out;
}
static bool parse_seed_text(std::string text, uint64_t& seed){
    text.erase(std::remove_if(text.begin(), text.end(), [](char ch){
        return ch == ' ' || ch == '\t';
    }), text.end());
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')){
        text = text.substr(2);
    }
    if (text.empty() || text.size() > 16
        || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos
    ){
        return false;
    }
    seed = std::stoull(text, nullptr, 16);
    return true;
}


StaticIvCalculator::StaticIvCalculator()
    : GroupOption(
        "IV Calculator (click to open)",
        LockMode::UNLOCK_WHILE_RUNNING,
        GroupOption::EnableMode::ALWAYS_ENABLED,
        false,
        false
    )
    , CHARACTERISTIC(
        "<b>Characteristic:</b><br>From the summary's second page. The stat it names has "
        "the highest IV, and that IV's remainder by 5 picks the text.",
        make_characteristic_database(),
        LockMode::UNLOCK_WHILE_RUNNING,
        CHARACTERISTIC_NONE
    )
    , NATURE(
        "<b>Nature:</b>",
        make_nature_database("Unknown"),
        LockMode::UNLOCK_WHILE_RUNNING,
        NATURE_NONE
    )
    , LEVEL("<b>Level:</b><br>Filled in from the encounter. 0 also means the encounter's level.", LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 100)
    , HP("<b>HP:</b><br>The stats from the summary screen, as just caught (no EVs). 0 if unknown.",
        LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 999)
    , ATTACK("<b>Atk:</b>", LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 999)
    , DEFENSE("<b>Def:</b>", LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 999)
    , SPATK("<b>SpA:</b>", LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 999)
    , SPDEF("<b>SpD:</b>", LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 999)
    , SPEED("<b>Speed:</b>", LockMode::UNLOCK_WHILE_RUNNING, 0, 0, 999)
    , FIND("", "Find IVs")
    , INFORMATION("")
    , IV_RESULT("")
    , SEED0(
        false,
        "<b>Matching Advances: Seed 0:</b><br>Empty uses the last run's seeds (also when the "
        "run found them itself), else the panel's Seed 0 and Seed 1.",
        LockMode::UNLOCK_WHILE_RUNNING,
        "", "from the last run / panel"
    )
    , SEED1(
        false,
        "<b>Matching Advances: Seed 1:</b>",
        LockMode::UNLOCK_WHILE_RUNNING,
        "", "from the last run / panel"
    )
    , SEARCH_FROM(
        "<b>Matching Advances: From:</b><br>From and To both 0: 200 either side of the last "
        "run's target, or 0 to 100,000 if there was none.",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, 0, 100000000
    )
    , SEARCH_TO(
        "<b>Matching Advances: To:</b><br>At most 1,000,000 past From.",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, 0, 100000000
    )
    , LAST_TARGET(
        "<b>Matching Advances: Last Target:</b><br>Filled in by each run, and kept when the "
        "program is closed. The matches show how far they are from it. 0: none.",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, 0, 100000000
    )
    , LAST_AIM(
        "<b>Matching Advances: Last Final A:</b><br>The advance the last run's final A was "
        "aimed at. 0: none.",
        LockMode::UNLOCK_WHILE_RUNNING,
        0, 0, 100000000
    )
    , MATCHES("")
{
    PA_ADD_OPTION(CHARACTERISTIC);
    PA_ADD_OPTION(NATURE);
    PA_ADD_OPTION(LEVEL);
    PA_ADD_OPTION(HP);
    PA_ADD_OPTION(ATTACK);
    PA_ADD_OPTION(DEFENSE);
    PA_ADD_OPTION(SPATK);
    PA_ADD_OPTION(SPDEF);
    PA_ADD_OPTION(SPEED);
    PA_ADD_OPTION(FIND);
    PA_ADD_STATIC(INFORMATION);
    PA_ADD_STATIC(IV_RESULT);
    PA_ADD_OPTION(SEED0);
    PA_ADD_OPTION(SEED1);
    PA_ADD_OPTION(SEARCH_FROM);
    PA_ADD_OPTION(SEARCH_TO);
    PA_ADD_OPTION(LAST_TARGET);
    PA_ADD_OPTION(LAST_AIM);
    PA_ADD_STATIC(MATCHES);
}



StaticEncounterRng_Descriptor::StaticEncounterRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StaticEncounterRng",
        STRING_POKEMON + " BDSP", "Static Encounter RNG",
        "",
        "Track the RNG from the player's blinks, wait for an advance that gives the "
        "static encounter you want, then turn and press A at that advance. "
        "Before starting, set Auto-Sleep to Never in the Switch's System Settings "
        "(Sleep Mode): the program presses nothing to keep the Switch awake, since any "
        "press would close the stop-fidgeting text box.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        //  Fix 1 (focus): with commands enabled, the console losing keyboard focus
        //  cancels the controller's queue mid-run (the timeline's final A once went in
        //  12.7 s early that way). Manual input mid-run only spoils the timing anyway.
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}


StaticEncounterRng::StaticEncounterRng(GameConsole::ConsoleSystemSession& system)
    : m_system(system)
    , m_section_watch("<font size=4><b>Blink watching:</b></font>")
    , EYE_X(
        "<b>Eye Box X (px):</b><br>Left edge of the box around the player's eye, in "
        "pixels of a 1920x1080 picture (on a 1280x720 capture, multiply by 1.5). "
        "The default is the bedroom position. The box shows in red when the program starts.",
        LockMode::LOCK_WHILE_RUNNING,
        904, 0, 1919
    )
    , EYE_Y(
        "<b>Eye Box Y (px):</b><br>Top edge of the box, in 1920x1080 pixels.",
        LockMode::LOCK_WHILE_RUNNING,
        486, 0, 1079
    )
    , EYE_WIDTH(
        "<b>Eye Box Width (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        41, 4, 400
    )
    , EYE_HEIGHT(
        "<b>Eye Box Height (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        53, 4, 400
    )
    , EYE_SOURCE(
        "<b>Eye Image:</b><br>What the player's open eye looks like. Capturing it at the "
        "start fits whatever lighting and camera the spot has, so the advance can be "
        "re-found right next to Heatran. The stock image only fits the bedroom.",
        eye_source_database(),
        LockMode::LOCK_WHILE_RUNNING,
        EyeSource::CAPTURE
    )
    , AUTO_EYE(
        "<b>Find Eye Automatically:</b><br>At the start, watch the middle of the screen for "
        "up to 30 s for the player's blinks and move the Eye Box onto the eye, zoomed or not. "
        "If the Pokemon blinks too, the blinking nearest the middle is taken as the player. "
        "If no steady blinking is seen, the Eye Box above is used as it is. Needs Eye Image "
        "set to capture.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , SEED0(
        false,
        "<b>Seed 0:</b><br>The first PokeFinder seed, in hex. Find it with the Blink Seed "
        "Finder program, somewhere nothing else blinks. Leave both seeds empty to find the "
        "seed here instead, from the player's blinks (about 6 minutes; needs The Pokemon "
        "Blinks Too off).",
        LockMode::LOCK_WHILE_RUNNING,
        "", "0123456789abcdef"
    )
    , SEED1(
        false,
        "<b>Seed 1:</b><br>The second PokeFinder seed, in hex.",
        LockMode::LOCK_WHILE_RUNNING,
        "", "0123456789abcdef"
    )
    , SEARCH_MAX(
        "<b>Search Up To:</b><br>The most advances that could have "
        "passed since the seeds were found (up to 100,000,000; with The Pokemon Blinks Too, "
        "up to 10,000,000). Larger takes longer and needs more blinks: with the Pokemon "
        "blinking, each try over 10,000,000 advances takes about 1 to 4 seconds.",
        LockMode::LOCK_WHILE_RUNNING,
        1000000, 100, 100000000
    )
    , POKEMON_BLINKS(
        "<b>The Pokemon Blinks Too:</b><br>Tick this in front of an encounter whose "
        "model blinks while you stand next to it. Its blinks use up RNG as well. The "
        "advance is then re-found the way Project_Xs's \"Reident 1 PK NPC\" does it.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , m_section_pokemon("<font size=4><b>Encounter:</b></font>")
    , ENCOUNTER_PRESET(
        "<b>Encounter:</b><br>Pick the legendary to fill in its level, perfect IVs, "
        "ability, gender and shiny lock from PokeFinder's tables. Custom uses the "
        "settings below instead.",
        make_preset_database(),
        LockMode::LOCK_WHILE_RUNNING,
        preset_index("heatran")
    )
    , TID("<b>TID:</b>", LockMode::LOCK_WHILE_RUNNING, 0)
    , SID("<b>SID:</b>", LockMode::LOCK_WHILE_RUNNING, 0)
    , LEVEL("<b>Level:</b>", LockMode::LOCK_WHILE_RUNNING, 70, 1, 100)
    , GUARANTEED_IVS(
        "<b>Guaranteed Perfect IVs:</b><br>3 for legendaries and mythicals, 0 otherwise.",
        LockMode::LOCK_WHILE_RUNNING,
        3, 0, 6
    )
    , ABILITY_KIND(
        "<b>Ability:</b>",
        make_ability_database(),
        LockMode::LOCK_WHILE_RUNNING,
        ABILITY_RANDOM
    )
    , GENDER_RATIO(
        "<b>Gender Ratio:</b><br>255 genderless, 254 always female, 0 always male, "
        "127 even, 31 seven males to one female, 63 three to one, 191 one to three.",
        LockMode::LOCK_WHILE_RUNNING,
        255, 0, 255
    )
    , SHINY_LOCKED("<b>Shiny Locked:</b>", LockMode::LOCK_WHILE_RUNNING, false)
    , SYNCHRONIZE(
        "<b>Synchronize Lead:</b>",
        make_nature_database("No Synchronize"),
        LockMode::LOCK_WHILE_RUNNING,
        NATURE_NONE
    )
    , m_section_filter("<font size=4><b>What you want:</b></font>")
    , SHINY_WANTED(
        "<b>Shiny:</b>",
        shiny_database(),
        LockMode::LOCK_WHILE_RUNNING,
        ShinyWanted::SHINY
    )
    , MIN_IV(
        "<b>Minimum IV:</b><br>Every stat must be at least this.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 31
    )
    , NATURE_WANTED(
        "<b>Nature:</b>",
        make_nature_database("Any"),
        LockMode::LOCK_WHILE_RUNNING,
        NATURE_NONE
    )
    , MAX_WAIT_MINUTES(
        "<b>Longest Wait (minutes):</b><br>Only targets this close are considered. "
        "Advances pass at about one a second here, so an hour is about 3,500.",
        LockMode::LOCK_WHILE_RUNNING,
        60, 1, 1440
    )
    , m_section_timing("<font size=4><b>Timing:</b></font>")
    , ENCOUNTER_OFFSET(
        "<b>Extra Encounter Offset:</b><br>The final A is pressed this many advances "
        "before the target, on top of the encounter's known delay (Heatran 84, see the "
        "log). Leave it at 0 at first. If you hit a later advance than the target, raise "
        "it by the difference; if earlier, lower it. With the Timeline's Measured blink model "
        "(Arceus), keep it at 0.",
        LockMode::LOCK_WHILE_RUNNING,
        0, -1000, 1000
    )
    , TURN_DIRECTION(
        "<b>Turn Before Pressing A:</b><br>The player must face the camera while "
        "blinks are watched. Pick the direction of the encounter so the program turns "
        "to it just before pressing A, or None if you are already facing it.",
        ShortcutDirection_Nullable(),
        LockMode::LOCK_WHILE_RUNNING,
        ShortcutDirection::UP
    )
    , PRESS_LATENCY_MS(
        "<b>Press Latency (ms):</b><br>How far ahead to send a press so it lands on "
        "time. Raise it if you keep landing late.",
        LockMode::LOCK_WHILE_RUNNING,
        50, 0, 1000
    )
    , MIN_PRESS_WINDOW(
        "<b>Minimum Press Window (s):</b><br>Skip targets whose final A has less time "
        "than this to land on the right advance (a Pokemon blink right next to a player "
        "tick makes it narrow). About 1 s is the widest. 0 to turn it off.",
        LockMode::LOCK_WHILE_RUNNING,
        0.80, 0.0, 1.0
    )
    , LEADIN_A_PRESSES(
        "<b>A Presses Before the Timed A:</b><br>For encounters that need more than one A "
        "to start the battle: how many A presses come after turning and before the timed A, "
        "which lands on the target advance. 1 for a cry then the battle (Heatran), more for "
        "longer dialogue (Regigigas). 0 if a single A starts the battle.",
        LockMode::LOCK_WHILE_RUNNING,
        1, 0, 20
    )
    , CRY_WAIT_MS(
        "<b>Time Between A Presses (ms):</b><br>The time between each of the A presses "
        "above, and from the last of them to the timed A. 0 also turns them off.",
        LockMode::LOCK_WHILE_RUNNING,
        3000, 0, 20000
    )
    , UNZOOM_BEFORE_TURN(
        "<b>Turn Off Zoom Before Turning:</b><br>Double-press Home just before turning, "
        "to switch off the Switch zoom you used to watch the eye.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , DIALOGUE_A_PRESSES(
        "<b>A Presses Before Turning:</b><br>How many times to press A after the zoom is "
        "off and before turning, to clear any dialogue on screen. 0 for none.",
        LockMode::LOCK_WHILE_RUNNING,
        2, 0, 10
    )
    , DIALOGUE_GAP_MS(
        "<b>Time After Each of Those A Presses (ms):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        600, 100, 5000
    )
    , HOLD_UP_SECONDS(
        "<b>Hold Up Before the A Presses (s):</b><br>After turning, hold Up on the d-pad "
        "this long before the A presses (to walk up to the encounter). 0 to skip. "
        "Only used with Custom: a preset sets its own (Palkia 13 s, others 0).",
        LockMode::LOCK_WHILE_RUNNING,
        0.0, 0.0, 120.0
    )
    , MASH_A_SECONDS(
        "<b>Mash A For (s):</b><br>Press A every 0.4 s for this long at the start of the Up "
        "hold (Up stays held), to get through dialogue on the way; then just Up. Always stops "
        "at least 2 s before the hold ends. 0 for no mashing. Only used with Custom: a preset "
        "sets its own (all 0; Arceus uses Timeline Mode).",
        LockMode::LOCK_WHILE_RUNNING,
        0.0, 0.0, 120.0
    )
    , SEQUENCE_START(
        "<b>Start the Sequence At (advances before the target):</b><br>When the zoom-off, "
        "turn, Up hold and A presses begin, counted back from the target advance (as in "
        "the blink timeline calculator). Any spare time is waited out just before the final "
        "A, which still lands where it is aimed. 0: start as late as the sequence allows. "
        "Only used with Custom: a preset sets its own (Arceus 227, others 0).",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 10000
    )
    , TIMELINE_MODE(
        "<b>Timeline Mode (Project_Xs):</b><br>For an encounter that appears at a cutscene "
        "(Arceus): after re-finding, walk Up to the flute prompt and answer it, start the timeline "
        "Start the Sequence At advances before the target, press the cutscene A 11 ticks later, "
        "then hold Up (mashing A at first) and press the final A when the player's and the "
        "Pokemon's blinks together reach the target minus the delay, as Project_Xs's Timeline does. "
        "Only used with Custom: a preset sets its own (Arceus on).",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , TIMED_A_PRESSES(
        "<b>Timed A Presses:</b><br>How many A presses at the timed moment, back to back "
        "(0.18 s apart). The first is the timed one; the rest are back-ups in case it is not "
        "taken. Only used with Custom: a preset sets its own (Palkia 2, others 1).",
        LockMode::LOCK_WHILE_RUNNING,
        1, 1, 3
    )
    , DRY_RUN(
        "<b>Dry Run:</b><br>Find the target and count down to it, but do not turn or "
        "press A. Useful to check the eye box and the clock first.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , SLEEP_WHEN_DONE(
        "<b>Put the Switch to Sleep When Done:</b><br>When the program finishes or stops "
        "with an error (not when you press Stop), hold Home to open the quick settings and "
        "pick Sleep Mode.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , ANTI_FIDGET(
        "<b>Stop Fidgeting:</b><br>What the program presses now and then so the player "
        "does not start an idle animation. Leave it on Nothing if you have already "
        "zoomed in and stopped the fidgeting yourself (+ then Left with the Underground "
        "tool) before pressing Start: any press could undo the zoom. Nothing presses no "
        "button at all while watching, so set Auto-Sleep to Never in the Switch's System "
        "Settings for long waits.",
        anti_fidget_database(),
        LockMode::LOCK_WHILE_RUNNING,
        AntiFidget::OFF
    )
    , FIDGET_EVERY_SECONDS(
        "<b>Stop Fidgeting Every (s):</b><br>How often to do it.",
        LockMode::LOCK_WHILE_RUNNING,
        60, 10, 600
    )
    , FIDGET_GAP_MS(
        "<b>Wait After + (ms):</b><br>Time between + and Left, so whatever + opens has "
        "come up before Left is pressed.",
        LockMode::LOCK_WHILE_RUNNING,
        600, 100, 3000
    )
    //  The keep-awake press (KEEP_AWAKE, KEEP_AWAKE_MINUTES) is gone; an old
    //  settings file just leaves those keys unused.
    //  Fast advance is always on (it used to be the DEX_ADVANCE checkbox; an old
    //  settings file just leaves that key unused). A near target still waits naturally.
    , DEX_ADVANCE_NOTE(
        "<b>Fast Advance in the Pokedex (always on):</b><br>For a target that is far off: turn the zoom "
        "off (double Home), clear dialogue (A, A), open the menu "
        "(X, cursor on the Pokedex), open the Pokedex (A), press Down to scroll "
        "a number of times (10 in the first round), close it (B, B), stop the fidget (+ then Left), "
        "zoom back in (double Home), then re-find the advance from blinks. It learns "
        "how many advances each Down press gives and repeats until the final A is within "
        "Stop Within (below). A target already that close is just waited for. Works with The "
        "Pokemon Blinks Too on or off."
    )
    , DEX_SWITCH(
        "<b>Fast Advance: Switch to the Game Pokedex With:</b><br>Pressed once right after "
        "the Pokedex opens, to go from the National Pokedex (mostly empty, advances slowly) "
        "to the Sinnoh one.",
        dex_switch_database(),
        LockMode::LOCK_WHILE_RUNNING,
        DexSwitch::R
    )
    , DEX_TARGET_MAX(
        "<b>Fast Advance: Look for Targets Up To (advances ahead):</b><br>Up to "
        "100,000,000.",
        LockMode::LOCK_WHILE_RUNNING,
        100000, 1000, 100000000
    )
    //  Replaces "Stop This Far Before the Press (advances)" (DEX_STOP_SHORT); an
    //  old settings file just leaves that key unused and this starts at 4.
    , DEX_CLOSE_MINUTES(
        "<b>Fast Advance: Stop Within (minutes):</b><br>Keep pressing Down until the "
        "natural wait to the final A is at most this long. The last round aims for about "
        "3 minutes before the press (2.5 when only the player blinks), so it does not overshoot.",
        LockMode::LOCK_WHILE_RUNNING,
        4.0, 1.5, 30.0
    )
    , DEX_FIRST_SCROLLS(
        "<b>Fast Advance: Down Presses in the First Round:</b><br>Used to learn how many "
        "advances one Down press gives. Later rounds are sized from that.",
        LockMode::LOCK_WHILE_RUNNING,
        10, 1, 1000
    )
    , DEX_SCROLL_GAP_MS(
        "<b>Fast Advance: Time After Each Down Press (ms):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        250, 50, 5000
    )
    , TARGET_DISPLAY()
{
    PA_ADD_STATIC(m_section_watch);
    PA_ADD_OPTION(PLAYER_MODEL);
    PA_ADD_OPTION(EYE_X);
    PA_ADD_OPTION(EYE_Y);
    PA_ADD_OPTION(EYE_WIDTH);
    PA_ADD_OPTION(EYE_HEIGHT);
    PA_ADD_OPTION(EYE_SOURCE);
    PA_ADD_OPTION(AUTO_EYE);
    PA_ADD_OPTION(SEED0);
    PA_ADD_OPTION(SEED1);
    PA_ADD_OPTION(SEARCH_MAX);
    PA_ADD_OPTION(POKEMON_BLINKS);

    PA_ADD_STATIC(m_section_pokemon);
    PA_ADD_OPTION(ENCOUNTER_PRESET);
    PA_ADD_OPTION(TID);
    PA_ADD_OPTION(SID);
    PA_ADD_OPTION(LEVEL);
    PA_ADD_OPTION(GUARANTEED_IVS);
    PA_ADD_OPTION(ABILITY_KIND);
    PA_ADD_OPTION(GENDER_RATIO);
    PA_ADD_OPTION(SHINY_LOCKED);
    PA_ADD_OPTION(SYNCHRONIZE);

    PA_ADD_STATIC(m_section_filter);
    PA_ADD_OPTION(SHINY_WANTED);
    PA_ADD_OPTION(MIN_IV);
    PA_ADD_OPTION(NATURE_WANTED);
    PA_ADD_OPTION(MAX_WAIT_MINUTES);

    PA_ADD_STATIC(m_section_timing);
    PA_ADD_OPTION(ENCOUNTER_OFFSET);
    PA_ADD_OPTION(TURN_DIRECTION);
    PA_ADD_OPTION(PRESS_LATENCY_MS);
    PA_ADD_OPTION(MIN_PRESS_WINDOW);
    PA_ADD_OPTION(LEADIN_A_PRESSES);
    PA_ADD_OPTION(CRY_WAIT_MS);
    PA_ADD_OPTION(UNZOOM_BEFORE_TURN);
    PA_ADD_OPTION(DIALOGUE_A_PRESSES);
    PA_ADD_OPTION(DIALOGUE_GAP_MS);
    PA_ADD_OPTION(HOLD_UP_SECONDS);
    PA_ADD_OPTION(MASH_A_SECONDS);
    PA_ADD_OPTION(SEQUENCE_START);
    PA_ADD_OPTION(TIMELINE_MODE);
    PA_ADD_OPTION(TIMED_A_PRESSES);
    PA_ADD_OPTION(DRY_RUN);
    PA_ADD_OPTION(SLEEP_WHEN_DONE);
    PA_ADD_OPTION(ANTI_FIDGET);
    PA_ADD_OPTION(FIDGET_EVERY_SECONDS);
    PA_ADD_OPTION(FIDGET_GAP_MS);
    PA_ADD_STATIC(DEX_ADVANCE_NOTE);
    PA_ADD_OPTION(DEX_SWITCH);
    PA_ADD_OPTION(DEX_TARGET_MAX);
    PA_ADD_OPTION(DEX_CLOSE_MINUTES);
    PA_ADD_OPTION(DEX_FIRST_SCROLLS);
    PA_ADD_OPTION(DEX_SCROLL_GAP_MS);

    PA_ADD_OPTION(IV_CALC);

    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);

    EYE_X.add_listener(*this);
    EYE_Y.add_listener(*this);
    EYE_WIDTH.add_listener(*this);
    EYE_HEIGHT.add_listener(*this);
    update_eye_preview();

    ENCOUNTER_PRESET.add_listener(*this);
    IV_CALC.FIND.add_listener(static_cast<ButtonListener&>(*this));
    update_iv_information();
}
ImageFloatBox StaticEncounterRng::eye_box() const{
    return ImageFloatBox(
        (double)(uint16_t)EYE_X / 1920.0, (double)(uint16_t)EYE_Y / 1080.0,
        (double)(uint16_t)EYE_WIDTH / 1920.0, (double)(uint16_t)EYE_HEIGHT / 1080.0
    );
}
void StaticEncounterRng::update_eye_preview(){
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
    m_eye_preview_box = eye_box();
    m_eye_preview = std::make_unique<OverlayBoxScope>(m_system.overlay(), COLOR_RED, m_eye_preview_box, "Eye Box");
}
void StaticEncounterRng::on_config_value_changed(void*){
    //  Redraw the Eye Box only when it moved, so typing in the IV calculator
    //  does not flicker it.
    ImageFloatBox box = eye_box();
    bool moved;
    {
        LockGuard<Mutex> lg(m_preview_lock);
        moved = m_eye_preview == nullptr
            || box.x != m_eye_preview_box.x || box.y != m_eye_preview_box.y
            || box.width != m_eye_preview_box.width || box.height != m_eye_preview_box.height;
    }
    if (moved){
        update_eye_preview();
    }
    update_iv_information();
}



static uint64_t parse_seed(Logger& logger, const std::string& label, std::string text){
    text.erase(std::remove_if(text.begin(), text.end(), [](char ch){
        return ch == ' ' || ch == '\t';
    }), text.end());
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')){
        text = text.substr(2);
    }
    if (text.empty() || text.size() > 16
        || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos
    ){
        throw UserSetupError(logger, label + " must be up to 16 hex digits. Got: \"" + text + "\"");
    }
    return std::stoull(text, nullptr, 16);
}
static bool seed_box_empty(std::string text){
    return text.find_first_not_of(" \t") == std::string::npos;
}


//  Watch the player's blinks until they pin down a single position after a
//  known state. Fills a BlinkRecovery the same way recover_state_from_blinks()
//  would, so the hold and re-anchor code that follows cannot tell the difference.
static BlinkRecovery reidentify_from_known_state(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const Xorshift128State& base_state,
    uint64_t search_max,
    //  Only positions from here up (the first blink's advance).
    uint64_t search_min = 0,
    //  A blink threshold learned by an earlier re-find, used until enough has
    //  been watched to learn it again (about 3 minutes). <= 0: learn it first.
    double known_threshold = -1,
    Seconds timeout = REIDENTIFY_TIMEOUT,
    //  Fewest blinks to try a fit with (more are collected while it is ambiguous).
    size_t min_blinks = REIDENTIFY_MIN_BLINKS
){
    BlinkRecovery ret;

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    WallClock deadline = current_time() + timeout;
    WallClock next_nudge = current_time() + config.keep_awake_interval;

    double estimated_threshold = known_threshold;
    size_t estimated_from = 0;
    size_t last_count = 0;
    size_t failures = 0;

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = "the advance was not re-found in "
                + std::to_string(timeout.count() / 60) + " minutes";
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);
        keep_awake_if_due(context, next_nudge, config.keep_awake_interval, config.nudge);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watchers, matches, origin)){
            continue;
        }

        if (estimated_threshold <= 0 || matches[0].size() >= estimated_from + estimated_from / 4){
            double learned = auto_blink_threshold(matches[0]);
            //  Keep a threshold handed in until there is enough to learn a new one.
            if (learned > 0 || known_threshold <= 0){
                estimated_threshold = learned;
                estimated_from = matches[0].size();
            }
        }
        if (!(estimated_threshold > 0)){
            display.set_note("Determining blink threshold...");
            continue;
        }

        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(matches, {estimated_threshold}, origin);
        const std::vector<BlinkEvent>& stream = streams[0];
        display.set_progress(stream.size(), min_blinks);

        if (stream.size() == last_count || stream.size() < min_blinks){
            continue;
        }
        last_count = stream.size();

        TickFit fit = fit_tick_period(stream);
        double period = fit.period_seconds > 0 ? fit.period_seconds : MEASURED_TICK_SECONDS;

        std::vector<uint32_t> intervals;
        bool bad_gap = false;
        for (size_t c = 1; c < stream.size(); c++){
            long long ticks = std::llround((stream[c].seconds - stream[c - 1].seconds) / period);
            if (ticks < 1){
                bad_gap = true;
                break;
            }
            intervals.emplace_back((uint32_t)ticks);
        }
        if (bad_gap){
            env.log("Two blinks landed on one tick, so the grouping is off. Waiting for more.",
                COLOR_ORANGE);
            continue;
        }

        ReidentifyRequest request;
        request.base_state = base_state;
        request.search_min = search_min;
        request.search_max = search_max;
        request.npcs = 1;
        request.method = ReidentifyMethod::Intervals;
        request.intervals = intervals;

        ReidentifyResult result = reidentify_advances(request, &env.logger());
        if (result.ambiguous){
            env.log(std::to_string(stream.size()) + " blinks fit "
                + std::to_string(result.match_count) + " positions. Collecting more.");
            continue;
        }
        if (!result.success){
            failures++;
            env.log(std::to_string(stream.size()) + " blinks: " + result.failure_reason,
                COLOR_ORANGE);
            if (failures >= REIDENTIFY_FAILURES_BEFORE_TRIM){
                //  A misread blink anywhere in the window spoils every fit, so start fresh.
                env.log("Dropping the blinks so far in case one was misread.", COLOR_ORANGE);
                watchers[0]->discard_before(current_time());
                failures = 0;
                last_count = 0;
            }
            continue;
        }

        env.log("Re-found from " + std::to_string(stream.size()) + " blinks.", COLOR_BLUE);
        ret.state = base_state;
        ret.clock.anchor_advance = result.advances_to_last_blink;
        ret.clock.anchor_time = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(stream.back().seconds)
        );
        ret.clock.tick_seconds = period;
        ret.clock.npcs = 1;
        ret.events = stream.size();
        ret.thresholds = {estimated_threshold};
        ret.slots = {0};
        ret.anchor_stream = 0;
        ret.success = true;
        return ret;
    }
}


static void turn(ProControllerContext& context, ShortcutDirection direction){
    switch (direction){
    case ShortcutDirection::UP:
        pbf_move_left_joystick(context, {0, +1}, TURN_TAP, TURN_SETTLE);
        break;
    case ShortcutDirection::DOWN:
        pbf_move_left_joystick(context, {0, -1}, TURN_TAP, TURN_SETTLE);
        break;
    case ShortcutDirection::LEFT:
        pbf_move_left_joystick(context, {-1, 0}, TURN_TAP, TURN_SETTLE);
        break;
    case ShortcutDirection::RIGHT:
        pbf_move_left_joystick(context, {+1, 0}, TURN_TAP, TURN_SETTLE);
        break;
    default:
        break;
    }
}




//
//  Encounters whose model blinks in the overworld (not Heatran)
//
//  The Pokemon's model draws from the same RNG every time it blinks, at its own
//  3 to 12 second rhythm, so the player's blinks no longer sit on a clean grid
//  of advances. This follows Project_Xs ("Reident 1 PK NPC"): find where the
//  player's blinks fit with the fewest extra rolls slipped in between them,
//  then go further than Project_Xs and pin down when the Pokemon blinks, so
//  the advances can be predicted forward in time rather than only counted.
//

//  Project_Xs records 20 blinks for this and keeps the range under 100k. The
//  sweep below is linear in the range: on simulated blinks, 10M advances took
//  about 1 s at 20 blinks and 3.5 s at 40, and stayed unique, so 10M is allowed.
const size_t NOISY_MIN_BLINKS = 20;
const size_t NOISY_MAX_BLINKS = 40;
const uint64_t NOISY_MAX_RANGE = 10000000;

//  Starts close to the fewest-extra-rolls fit that are worth checking properly.
const size_t NOISY_CANDIDATES = 256;
const size_t NOISY_EXTRA_SKIPS = 6;

//  Step used when trying out when the Pokemon's next blink is due.
const double NOISY_PHASE_STEP = 0.02;

//  Press windows narrower than this are flagged, since a Pokemon blink lands
//  right beside a player tick and the press could fall on either side.
const double NOISY_TIGHT_WINDOW = 0.25;


//  The two things drawing from the RNG, run forward in time.
struct NoisySim{
    Xorshift128 rng;
    uint64_t count = 0;         //  Advances consumed so far.
    double next_tick = 0;       //  Seconds from the shared origin.
    double next_pokemon = 0;
    double tick = MEASURED_TICK_SECONDS;

    double next_time() const{
        return std::min(next_tick, next_pokemon);
    }

    //  Consume one advance. Returns its time. "player_tick" says which kind it was.
    double step(bool& player_tick, uint32_t& roll){
        roll = rng.next();
        count++;
        if (next_tick <= next_pokemon){
            player_tick = true;
            double when = next_tick;
            next_tick += tick;
            return when;
        }
        player_tick = false;
        double when = next_pokemon;
        next_pokemon += bdsp_pokemon_blink_interval(roll);
        return when;
    }

    //  Run forward until the next advance would be after "seconds".
    void run_until(double seconds){
        bool player_tick;
        uint32_t roll;
        while (next_time() <= seconds){
            step(player_tick, roll);
        }
    }
};


struct NoisyFit{
    bool success = false;
    bool ambiguous = false;
    std::string failure_reason;
    NoisySim sim;               //  Positioned just after the last player blink.
    size_t pokemon_rolls = 0;
    double phase_low = 0;
    double phase_high = 0;
    bool estimated = false;     //  No Pokemon blink timing fit, so it was guessed.
    //  The advance count just after each observed player tick (one per tick,
    //  blink or not), the first at "first_tick_seconds" and then one period
    //  apart. Only used to compare two fits at the same moment.
    std::vector<uint64_t> tick_counts;
    double first_tick_seconds = 0;
};


//  Player ticks from the first blink to the last, true where the player blinked.
static std::vector<bool> ticks_from_intervals(const std::vector<uint32_t>& intervals){
    std::vector<bool> ticks{true};
    for (uint32_t interval : intervals){
        for (uint32_t c = 1; c < interval; c++){
            ticks.push_back(false);
        }
        ticks.push_back(true);
    }
    return ticks;
}


//  Simulate from "start" with the Pokemon's next blink "phase" seconds after
//  the moment just before the first observed tick, and check that the player
//  blinks exactly where they were seen. On success "sim" is left just after
//  the last observed tick.
static bool simulate_fit(
    const Xorshift128State& base, uint64_t start,
    const std::vector<bool>& ticks, double first_tick_seconds, double period,
    double phase, NoisySim& sim, size_t& pokemon_rolls,
    std::vector<uint64_t>* tick_counts = nullptr
){
    if (tick_counts != nullptr){
        tick_counts->clear();
    }
    sim.rng = Xorshift128(base);
    sim.rng.advance(start);
    sim.count = start;
    sim.tick = period;
    sim.next_tick = first_tick_seconds;
    sim.next_pokemon = first_tick_seconds - period / 2 + phase;
    pokemon_rolls = 0;

    size_t seen = 0;
    while (seen < ticks.size()){
        bool player_tick;
        uint32_t roll;
        sim.step(player_tick, roll);
        if (!player_tick){
            pokemon_rolls++;
            continue;
        }
        if (npc_blinks(roll) != ticks[seen]){
            return false;
        }
        if (tick_counts != nullptr){
            tick_counts->push_back(sim.count);
        }
        seen++;
    }
    return true;
}


static NoisyFit fit_with_pokemon_blinks(
    Logger& logger,
    const Xorshift128State& base,
    const std::vector<uint32_t>& intervals,
    double last_blink_seconds, double period,
    uint64_t search_min, uint64_t search_max,
    Cancellable& cancellable
){
    NoisyFit ret;
    std::vector<bool> ticks = ticks_from_intervals(intervals);
    size_t length = ticks.size();
    size_t window = length * 4 / 3 + 1;
    double first_tick_seconds = last_blink_seconds - (double)(length - 1) * period;

    if (search_max <= search_min){
        ret.failure_reason = "the search range is empty";
        return ret;
    }
    uint64_t span = search_max - search_min;

    //  1. Project_Xs's matching: slide along the RNG and count how many rolls
    //     have to be handed to the Pokemon for the player's blinks to line up.
    std::vector<uint8_t> flags((size_t)(span + window));
    {
        Xorshift128 rng(base);
        rng.advance(search_min);
        for (uint8_t& flag : flags){
            flag = npc_blinks(rng.next()) ? 1 : 0;
        }
    }

    struct Candidate{
        size_t skips;
        uint64_t start;
    };
    std::vector<Candidate> candidates;
    size_t best = (size_t)-1;
    for (uint64_t a = 0; a < span; a++){
        if ((a & 0xffff) == 0){
            cancellable.throw_if_cancelled();
        }
        size_t limit = best == (size_t)-1 ? (size_t)-1 : best + NOISY_EXTRA_SKIPS;
        size_t j = (size_t)a;
        size_t end = (size_t)a + window;
        size_t skips = 0;
        bool ok = true;
        for (size_t i = 0; i < length && ok; i++){
            while (j < end && (flags[j] != 0) != ticks[i]){
                j++;
                skips++;
            }
            if (j >= end || skips > limit){
                ok = false;
            }
            j++;
        }
        if (!ok){
            continue;
        }
        candidates.push_back({skips, search_min + a});
        best = std::min(best, skips);
    }
    if (candidates.empty()){
        ret.failure_reason = "no position in the range fits the player's blinks";
        return ret;
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& x, const Candidate& y){
        return x.skips < y.skips;
    });
    if (candidates.size() > NOISY_CANDIDATES){
        candidates.resize(NOISY_CANDIDATES);
    }

    //  2. Project_Xs's answer: the one start with the fewest extra rolls. If two
    //     or more share it, more blinks are needed.
    size_t at_best = 0;
    for (const Candidate& candidate : candidates){
        if (candidate.skips == best){
            at_best++;
        }
    }
    if (at_best > 1){
        ret.ambiguous = true;
        ret.failure_reason = std::to_string(at_best) + " positions fit with "
            + std::to_string(best) + " extra rolls";
        return ret;
    }
    const Candidate& chosen = candidates[0];

    //  3. Then work out when the Pokemon blinks next, for the forecast. The
    //     widest stretch of blink timings that fits is used. If none fits
    //     exactly, the time of its last roll is taken from between the two
    //     player ticks it fell between.
    const double longest = BDSP_POKEMON_BLINK_MAX_SECONDS + BDSP_POKEMON_BLINK_OFFSET_SECONDS;
    double best_low = 0, best_high = -1;
    {
        bool in_stretch = false;
        double low = 0, high = 0;
        for (double phase = NOISY_PHASE_STEP; phase <= longest; phase += NOISY_PHASE_STEP){
            NoisySim sim;
            size_t rolls = 0;
            if (simulate_fit(base, chosen.start, ticks, first_tick_seconds, period, phase, sim, rolls)){
                if (!in_stretch){
                    in_stretch = true;
                    low = phase;
                }
                high = phase;
            }else if (in_stretch){
                in_stretch = false;
                if (high - low > best_high - best_low){
                    best_low = low;
                    best_high = high;
                }
            }
        }
        if (in_stretch && high - low > best_high - best_low){
            best_low = low;
            best_high = high;
        }
    }
    if (best_high >= best_low){
        size_t rolls = 0;
        simulate_fit(base, chosen.start, ticks, first_tick_seconds, period,
            (best_low + best_high) / 2, ret.sim, rolls, &ret.tick_counts);
        ret.pokemon_rolls = rolls;
        ret.phase_low = 0;
        ret.phase_high = best_high - best_low;
    }else{
        ret.tick_counts.clear();
        //  Walk the matching again and note the Pokemon's last roll.
        Xorshift128 rng(base);
        rng.advance(chosen.start);
        uint64_t count = chosen.start;
        double last_time = -1;
        uint32_t last_roll = 0;
        size_t rolls = 0;
        for (size_t i = 0; i < ticks.size(); i++){
            while (true){
                uint32_t roll = rng.next();
                count++;
                if (npc_blinks(roll) == ticks[i]){
                    break;
                }
                rolls++;
                last_roll = roll;
                last_time = first_tick_seconds + ((double)i - 0.5) * period;
            }
            ret.tick_counts.push_back(count);
        }
        ret.sim.rng = rng;
        ret.sim.count = count;
        ret.sim.tick = period;
        ret.sim.next_tick = first_tick_seconds + (double)ticks.size() * period;
        ret.sim.next_pokemon = last_time >= 0
            ? last_time + bdsp_pokemon_blink_interval(last_roll)
            : ret.sim.next_tick - period / 2;
        if (ret.sim.next_pokemon < ret.sim.next_tick - period){
            ret.sim.next_pokemon = ret.sim.next_tick - period / 2;
        }
        ret.pokemon_rolls = rolls;
        ret.phase_low = 0;
        ret.phase_high = 0;
    }
    ret.estimated = !(best_high >= best_low);
    logger.log(
        "Fit found (Project_Xs): advance " + std::to_string(ret.sim.count) + " after the last blink, "
        + std::to_string(ret.pokemon_rolls) + " extra rolls went to the Pokemon. "
        + (best_high >= best_low
            ? "Its blink timing fits for a " + tostr_fixed(best_high - best_low, 2) + "s stretch."
            : std::string("Its blink timing is estimated.")),
        COLOR_BLUE
    );
    ret.first_tick_seconds = first_tick_seconds;
    ret.success = true;
    return ret;
}


//  Watch the player's blinks until they place the RNG with the Pokemon's
//  blinks accounted for.
static NoisyFit reidentify_with_pokemon_blinks(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const Xorshift128State& base_state,
    uint64_t search_max,
    WallClock& origin_out,
    double& threshold_out,
    uint64_t search_min = 0
){
    NoisyFit ret;

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    WallClock deadline = current_time() + REIDENTIFY_TIMEOUT;
    WallClock next_nudge = current_time() + config.keep_awake_interval;

    double estimated_threshold = -1;
    size_t estimated_from = 0;
    size_t last_count = 0;

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = "the advance was not re-found in "
                + std::to_string(REIDENTIFY_TIMEOUT.count() / 60) + " minutes";
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);
        keep_awake_if_due(context, next_nudge, config.keep_awake_interval, config.nudge);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watchers, matches, origin)){
            continue;
        }
        if (estimated_threshold <= 0 || matches[0].size() >= estimated_from + estimated_from / 4){
            estimated_threshold = auto_blink_threshold(matches[0]);
            estimated_from = matches[0].size();
        }
        if (!(estimated_threshold > 0)){
            display.set_note("Determining blink threshold...");
            continue;
        }

        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(matches, {estimated_threshold}, origin);
        const std::vector<BlinkEvent>& stream = streams[0];
        display.set_progress(stream.size(), NOISY_MIN_BLINKS);
        if (stream.size() == last_count || stream.size() < NOISY_MIN_BLINKS){
            continue;
        }
        last_count = stream.size();

        TickFit fit = fit_tick_period(stream);
        double period = fit.period_seconds > 0 ? fit.period_seconds : MEASURED_TICK_SECONDS;

        std::vector<uint32_t> intervals;
        bool bad_gap = false;
        for (size_t c = 1; c < stream.size(); c++){
            long long ticks = std::llround((stream[c].seconds - stream[c - 1].seconds) / period);
            if (ticks < 1){
                bad_gap = true;
                break;
            }
            intervals.emplace_back((uint32_t)ticks);
        }
        if (bad_gap){
            env.log("Two blinks landed on one tick, so the grouping is off. Waiting for more.",
                COLOR_ORANGE);
            continue;
        }

        NoisyFit result = fit_with_pokemon_blinks(
            env.logger(), base_state, intervals, stream.back().seconds, period,
            search_min, search_max, context
        );
        if (result.success){
            origin_out = origin;
            threshold_out = estimated_threshold;
            return result;
        }
        if (result.ambiguous){
            env.log(std::to_string(stream.size()) + " blinks: " + result.failure_reason
                + ". Collecting more.");
        }else{
            env.log(std::to_string(stream.size()) + " blinks: " + result.failure_reason + ".",
                COLOR_ORANGE);
        }
        if (stream.size() >= NOISY_MAX_BLINKS){
            env.log("Starting the blinks over in case one was misread.", COLOR_ORANGE);
            watchers[0]->discard_before(current_time());
            last_count = 0;
        }
    }
}


//  Re-fit on the most recent blinks, in a narrow range around the prediction,
//  so that a Pokemon blink predicted on the wrong side of a player tick does
//  not carry the forecast off for good.
const size_t REFIT_BLINKS = 30;
const uint64_t REFIT_MARGIN = 500;

//  A target has to be at least this far off for the last re-fit to fit in first.
const double LAST_REFIT_LEAD = 20;

//  The final checks and the last re-fit also fit the last this many blinks on
//  their own; the two fits have to agree for the press to go ahead.
const size_t DUAL_SHORT_BLINKS = 20;

//  Where the last re-fit put its last observed player tick. The next re-fit
//  says where it puts that same tick, so a fit that disagrees with the last
//  one can be told apart from a forecast that slipped. Logging only.
struct RefitAnchor{
    bool valid = false;
    WallClock when;
    WallClock made;     //  when that re-fit ran
    uint64_t count = 0;
};

static bool refit_recent(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    const Xorshift128State& base_state, double threshold,
    uint64_t low, uint64_t high,
    NoisySim& sim, WallClock& origin,
    int64_t& moved_out, bool& estimated_out,
    RefitAnchor& anchor,
    bool& fits_agree_out
){
    moved_out = 0;
    estimated_out = false;
    fits_agree_out = false;
    std::vector<std::vector<BlinkMatchSample>> matches;
    WallClock new_origin = WallClock::max();
    if (!collect_blink_matches(watchers, matches, new_origin)){
        return false;
    }
    std::vector<std::vector<BlinkEvent>> streams = build_blink_streams(matches, {threshold}, new_origin);
    std::vector<BlinkEvent> stream = streams[0];
    if (stream.size() < NOISY_MIN_BLINKS){
        env.log("Re-fit skipped: only " + std::to_string(stream.size()) + " recent blinks.", COLOR_ORANGE);
        return false;
    }
    if (stream.size() > REFIT_BLINKS){
        stream.erase(stream.begin(), stream.end() - REFIT_BLINKS);
    }
    TickFit fit = fit_tick_period(stream);
    double period = fit.period_seconds > 0 ? fit.period_seconds : sim.tick;
    std::vector<uint32_t> intervals;
    for (size_t c = 1; c < stream.size(); c++){
        long long ticks = std::llround((stream[c].seconds - stream[c - 1].seconds) / period);
        if (ticks < 1){
            return false;
        }
        intervals.emplace_back((uint32_t)ticks);
    }
    WallClock long_started = current_time();
    NoisyFit result = fit_with_pokemon_blinks(
        env.logger(), base_state, intervals, stream.back().seconds, period, low, high, context
    );
    double long_took = std::chrono::duration<double>(current_time() - long_started).count();
    if (!result.success){
        env.log("Re-fit found nothing usable (" + result.failure_reason + "), so the "
            "forecast stands.", COLOR_ORANGE);
        return false;
    }

    //  A second fit on only the last DUAL_SHORT_BLINKS of the same blinks, up to
    //  the same last blink: both have to put that blink on the same advance.
    {
        size_t long_blinks = stream.size();
        //  Named for the full counts, with the actual count when fewer blinks were kept.
        const std::string LONG_NAME = "30-blink fit" + (long_blinks < REFIT_BLINKS
            ? " (" + std::to_string(long_blinks) + " blinks so far)" : std::string());
        const std::string SHORT_NAME = "20-blink fit";
        if (long_blinks <= DUAL_SHORT_BLINKS){
            fits_agree_out = true;
            env.log("Dual fit: only " + std::to_string(long_blinks) + " blinks so far, so the "
                + SHORT_NAME + " is the same as the 30-blink fit (took "
                + tostr_fixed(long_took * 1000, 0) + " ms).", COLOR_BLUE);
        }else{
            std::vector<uint32_t> short_intervals(intervals.end() - (DUAL_SHORT_BLINKS - 1), intervals.end());
            WallClock short_started = current_time();
            NoisyFit short_fit = fit_with_pokemon_blinks(
                env.logger(), base_state, short_intervals, stream.back().seconds, period, low, high, context
            );
            double short_took = std::chrono::duration<double>(current_time() - short_started).count();
            std::string timing = " (30-blink fit took " + tostr_fixed(long_took * 1000, 0) + " ms, "
                + SHORT_NAME + " " + tostr_fixed(short_took * 1000, 0) + " ms)";
            if (!short_fit.success){
                env.log("Dual fit: " + LONG_NAME + " says " + std::to_string(result.sim.count)
                    + ", " + SHORT_NAME + " found nothing (" + short_fit.failure_reason + "): disagree" + timing + ".",
                    COLOR_ORANGE);
            }else{
                fits_agree_out = short_fit.sim.count == result.sim.count;
                //  Their forecasts 5 s from now, which can differ even when they agree
                //  on the blink (the Pokemon's blink timing).
                double ahead = std::chrono::duration<double>(current_time() - new_origin).count() + 5;
                NoisySim long_ahead = result.sim;
                long_ahead.run_until(ahead);
                NoisySim short_ahead = short_fit.sim;
                short_ahead.run_until(ahead);
                int64_t forecast_differ = (int64_t)short_ahead.count - (int64_t)long_ahead.count;
                env.log("Dual fit: " + LONG_NAME + " says " + std::to_string(result.sim.count)
                    + ", " + SHORT_NAME + " says " + std::to_string(short_fit.sim.count) + ": "
                    + (fits_agree_out ? "agree" : "disagree")
                    + (forecast_differ != 0
                        ? " (their forecasts 5 s ahead differ by " + std::to_string(forecast_differ) + ")"
                        : std::string(""))
                    + timing + ".",
                    fits_agree_out ? COLOR_BLUE : COLOR_ORANGE);
            }
        }
    }

    //  Compare the two forecasts a few seconds ahead to see whether they had split.
    double probe = std::chrono::duration<double>(current_time() - new_origin).count() + 5;
    NoisySim old_ahead = sim;
    old_ahead.run_until(probe + std::chrono::duration<double>(new_origin - origin).count());
    NoisySim new_ahead = result.sim;
    new_ahead.run_until(probe);
    int64_t moved = (int64_t)new_ahead.count - (int64_t)old_ahead.count;
    env.log("Re-fit: forecast moved by " + std::to_string(moved) + " advance(s).",
        moved == 0 ? COLOR_BLUE : COLOR_ORANGE);

    //  Both fits at the same moment: the last fit's last observed tick, which
    //  the new fit saw too. Agreeing there means any move came from the
    //  forecast between the fits (an unseen Pokemon blink on the other side of
    //  a tick); disagreeing means the fits themselves differ.
    auto tick_wall = [&](size_t index){
        double seconds = result.first_tick_seconds + (double)index * period;
        return new_origin + std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(seconds));
    };
    if (anchor.valid && !result.tick_counts.empty()){
        double from_first = std::chrono::duration<double>(anchor.when - tick_wall(0)).count();
        long long index = std::llround(from_first / period);
        if (index < 0 || index >= (long long)result.tick_counts.size()){
            env.log("Fit check: the earlier fit's last tick is outside the latest fit's blinks, "
                "so they cannot be compared.");
        }else{
            double off = std::chrono::duration<double>(anchor.when - tick_wall((size_t)index)).count();
            int64_t differ = (int64_t)result.tick_counts[(size_t)index] - (int64_t)anchor.count;
            double ago = std::chrono::duration<double>(current_time() - anchor.when).count();
            double made_ago = std::chrono::duration<double>(current_time() - anchor.made).count();
            env.log("Fit check, latest fit against the earlier fit (made " + tostr_fixed(made_ago, 0)
                + " s ago): at the earlier fit's last tick (" + tostr_fixed(ago, 0)
                + " s ago, matched within " + tostr_fixed(std::abs(off), 2) + " s) the latest fit says advance "
                + std::to_string(result.tick_counts[(size_t)index]) + ", the earlier fit said "
                + std::to_string(anchor.count) + ": "
                + (differ == 0
                    ? std::string("they agree")
                    : "they differ by " + std::to_string(differ))
                + (moved == 0 ? "." : differ == 0
                    ? ", so the move came from the forecast between them."
                    : ", so the fits themselves disagree."),
                differ == 0 ? COLOR_BLUE : COLOR_ORANGE);
        }
    }
    if (!result.tick_counts.empty()){
        anchor.valid = true;
        anchor.made = current_time();
        anchor.when = tick_wall(result.tick_counts.size() - 1);
        anchor.count = result.tick_counts.back();
    }

    moved_out = moved;
    estimated_out = result.estimated;
    sim = result.sim;
    origin = new_origin;
    return true;
}


static double seconds_since(WallClock origin){
    return std::chrono::duration<double>(current_time() - origin).count();
}
static WallClock at_seconds(WallClock origin, double seconds){
    return origin + std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(seconds));
}


//  What one item of the top strip shows: fixed text, the live advance, or the
//  countdown to the final A. The program thread sets it; the overlay's ticker
//  reads it about every 100 ms.
class LiveText{
public:
    void set_text(std::string text, Color color = COLOR_WHITE){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::TEXT;
        m_text = std::move(text);
        m_color = color;
    }
    //  "Advance N", run forward from a Pokemon-blinks forecast.
    void set_advance(const NoisySim& sim, WallClock origin){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::NOISY_ADVANCE;
        m_sim = sim;
        m_origin = origin;
    }
    //  "Advance N", from the player-only clock.
    void set_advance(const AdvanceClock& clock){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::CLOCK_ADVANCE;
        m_clock = clock;
    }
    //  While the advance is being re-found: keep the last number shown, marked.
    void set_refinding(){
        Color color;
        std::string last = current(color);
        LockGuard<Mutex> lg(m_lock);
        if (m_mode == Mode::NOISY_ADVANCE || m_mode == Mode::CLOCK_ADVANCE){
            m_text = last + " (re-finding)";
        }else{
            m_text = "Advance: re-finding";
        }
        m_mode = Mode::TEXT;
        m_color = COLOR_CYAN;
    }
    //  "Final A in m:ss.s".
    void set_countdown(WallClock press_at){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::COUNTDOWN;
        m_press_at = press_at;
    }

    std::string current(Color& color){
        LockGuard<Mutex> lg(m_lock);
        switch (m_mode){
        case Mode::TEXT:
            color = m_color;
            return m_text;
        case Mode::NOISY_ADVANCE:
            m_sim.run_until(seconds_since(m_origin));
            color = COLOR_CYAN;
            return "Advance " + std::to_string(m_sim.count);
        case Mode::CLOCK_ADVANCE:
            color = COLOR_CYAN;
            return "Advance " + std::to_string(m_clock.advance_at(current_time()));
        case Mode::COUNTDOWN:{
            double left = std::chrono::duration<double>(m_press_at - current_time()).count();
            if (left < 0){
                left = 0;
            }
            uint64_t minutes = (uint64_t)(left / 60);
            double seconds = left - (double)minutes * 60;
            color = left <= 10 ? COLOR_YELLOW : COLOR_WHITE;
            return "Final A in " + std::to_string(minutes) + ":"
                + (seconds < 10 ? "0" : "") + tostr_fixed(seconds, 1);
        }
        }
        color = COLOR_WHITE;
        return "";
    }

private:
    enum class Mode{
        TEXT,
        NOISY_ADVANCE,
        CLOCK_ADVANCE,
        COUNTDOWN,
    };
    Mutex m_lock;
    Mode m_mode = Mode::TEXT;
    std::string m_text;
    Color m_color = COLOR_WHITE;
    NoisySim m_sim;
    WallClock m_origin;
    AdvanceClock m_clock;
    WallClock m_press_at;
};

//  A strip along the top of the video, left of the Sys/App/FPS block (which
//  starts at 78% of the width): the advance on the left, the target in the
//  middle, the countdown to the final A on the right, each with a smaller
//  second row under it. A dark see-through image sits behind the text.
//
//  Nothing redraws positioned text on its own, so this registers itself as an
//  overlay stat that shows nothing: the overlay's stats thread calls
//  get_current() about every 100 ms, and that refreshes the texts. A text
//  already on the overlay is never written to; the new message goes into the
//  other of two buffers, which is added before the old one is removed.
class StaticRngOverlay : public OverlayStat{
public:
    static constexpr double STRIP_WIDTH = 0.77;
    static constexpr double STRIP_HEIGHT = 0.075;

    StaticRngOverlay(VideoOverlay& overlay)
        : m_overlay(overlay)
        , m_slots{
            Slot(0.010, 0.032, 2.0), Slot(0.010, 0.062, 1.6),
            Slot(0.230, 0.032, 2.0), Slot(0.230, 0.062, 1.6),
            Slot(0.560, 0.032, 2.0), Slot(0.560, 0.062, 1.6),
        }
    {
        ImageRGB32 shade(4, 4);
        shade.fill(0xb4000000);     //  black, about 70% opaque
        m_background = std::make_unique<OverlayImageScope>(
            overlay, std::move(shade), ImageFloatBox(0, 0, STRIP_WIDTH, STRIP_HEIGHT)
        );
        advance.set_text("Advance: not found yet", COLOR_CYAN);
        target.set_text("Target: not picked yet");
        countdown.set_text("Final A: not scheduled");
        overlay.add_stat(*this);
    }
    ~StaticRngOverlay(){
        //  Once this returns, the stats thread is no longer inside get_current().
        m_overlay.remove_stat(*this);
        for (Slot& slot : m_slots){
            if (slot.shown >= 0){
                remove_buffer(slot, slot.shown);
            }
        }
    }

    LiveText advance;           //  top left
    LiveText status;            //  under it
    LiveText target;            //  top middle
    LiveText details;           //  under it
    LiveText countdown;         //  top right
    LiveText phase;             //  under it

    virtual OverlayStatSnapshot get_current() override{
        LiveText* sources[] = {&advance, &status, &target, &details, &countdown, &phase};
        for (size_t c = 0; c < std::size(m_slots); c++){
            Color color;
            std::string message = sources[c]->current(color);
            //  Cut a text that would run into the next column.
            if (message.size() > MAX_CHARS[c]){
                message = message.substr(0, MAX_CHARS[c] - 3) + "...";
            }
            //  The second row (odd slots) is light grey unless it has its own color.
            if (c % 2 == 1 && color == COLOR_WHITE){
                color = Color(0xffd0d0d0);
            }
            Slot& slot = m_slots[c];
            if (slot.shown >= 0 && message == slot.message && color == slot.color){
                continue;
            }
            slot.message = message;
            slot.color = color;
            int next = slot.shown == 0 ? 1 : 0;
            for (OverlayText& shadow : slot.shadows[next]){
                shadow.message = message;
                m_overlay.add_text(shadow);
            }
            OverlayText& text = slot.buffers[next];
            text.message = std::move(message);
            text.color = color;
            m_overlay.add_text(text);
            if (slot.shown >= 0){
                remove_buffer(slot, slot.shown);
            }
            slot.shown = next;
        }
        return OverlayStatSnapshot();   //  nothing in the stats list itself
    }

private:
    //  Each text has a black copy offset to each corner under it, so it reads
    //  on a bright scene even with the overlay's Images off (no dark strip).
    //  The overlay draws texts in address order, so "shadows" must come
    //  before "buffers" in the struct to be drawn first.
    static constexpr double OUTLINE_X = 0.0010;
    static constexpr double OUTLINE_Y = 0.0018;
    //  The most characters each slot fits before the next column: top rows
    //  about 0.0068 of the width a character, second rows about 0.0051.
    static constexpr size_t MAX_CHARS[6] = {30, 40, 46, 62, 29, 39};
    struct Slot{
        OverlayText shadows[2][4];
        OverlayText buffers[2];
        int shown = -1;
        std::string message;
        Color color;
        Slot(double x, double y, double font_size)
            : shadows{
                {
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y + OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y + OUTLINE_Y, font_size),
                },
                {
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y + OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y + OUTLINE_Y, font_size),
                },
            }
            , buffers{
                OverlayText(COLOR_WHITE, "", x, y, font_size),
                OverlayText(COLOR_WHITE, "", x, y, font_size),
            }
        {}
    };
    void remove_buffer(Slot& slot, int index){
        m_overlay.remove_text(slot.buffers[index]);
        for (OverlayText& shadow : slot.shadows[index]){
            m_overlay.remove_text(shadow);
        }
    }

    VideoOverlay& m_overlay;
    std::unique_ptr<OverlayImageScope> m_background;
    Slot m_slots[6];
};

//  "Shiny Star, Adamant, 31/31/31/31/31/31" for the line under the target.
static std::string short_result(const BdspPokemonResult& result){
    std::string ret = result.shiny == BdspShiny::None ? "Not shiny" : bdsp_shiny_name(result.shiny);
    ret += ", ";
    ret += bdsp_nature_name(result.nature);
    ret += ", ";
    for (size_t c = 0; c < 6; c++){
        if (c > 0){
            ret += "/";
        }
        ret += std::to_string(result.ivs[c]);
    }
    return ret;
}


//  Before turning: switch the zoom off and clear any dialogue.
struct PrepPresses{
    bool unzoom = false;
    uint8_t a_presses = 0;
    Milliseconds a_gap = 600ms;

    double seconds() const{
        double ret = 0;
        if (unzoom){
            ret += std::chrono::duration<double>(UNZOOM_TOTAL).count();
        }
        ret += a_presses * std::chrono::duration<double>(80ms + a_gap).count();
        if (ret > 0){
            ret += 0.3;     //  slack, so the turn still starts on time
        }
        return ret;
    }
    static constexpr Milliseconds UNZOOM_TOTAL = 50ms + 100ms + 50ms + 1000ms;
};
static void run_prep(SingleSwitchProgramEnvironment& env, ProControllerContext& context, const PrepPresses& prep){
    if (prep.unzoom){
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 1000ms);
    }
    for (uint8_t c = 0; c < prep.a_presses; c++){
        pbf_press_button(context, BUTTON_A, 80ms, prep.a_gap);
    }
    context.wait_for_all_requests();
    if (prep.unzoom || prep.a_presses > 0){
        env.log(std::string(prep.unzoom ? "Double-pressed Home to turn off the zoom. " : "")
            + "Pressed A " + std::to_string(prep.a_presses) + " time(s) to clear dialogue.");
    }
}

//  Whether a dialogue box (such as "There's a time and place...") is on the
//  unzoomed screen: most of 5 frames. As in the Blink Seed Finder.
static bool time_and_place_showing(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ShortDialogDetector detector;
    VideoOverlaySet overlays(env.console.overlay());
    detector.make_overlays(overlays);
    size_t seen = 0;
    size_t frames = 0;
    for (size_t c = 0; c < 5; c++){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (snapshot){
            frames++;
            if (detector.detect(*snapshot.frame)){
                seen++;
            }
        }
        context.wait_for(std::chrono::milliseconds(150));
    }
    env.log("Dialogue box seen in " + std::to_string(seen) + " of " + std::to_string(frames) + " frames.");
    return frames > 0 && seen * 2 > frames;
}

//  At the start of a run: the player only stays still with the Explorer Kit's
//  "There's a time and place" box up. Checks for it (unzoomed) and, only if it
//  is missing, opens it with + then Left as fast advance does, so a box that is
//  already up is never pressed on. The dialogue A presses before the turn
//  close it as usual.
static void stop_fidgeting_at_start(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, bool zoomed, Milliseconds fidget_gap
){
    if (zoomed){
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 1500ms);
        context.wait_for_all_requests();
    }
    if (time_and_place_showing(env, context)){
        env.log("The \"time and place\" box is up, so the player will not fidget.", COLOR_BLUE);
    }else{
        env.log("No \"time and place\" box: + then Left (Explorer Kit) so the player stops fidgeting.");
        pbf_press_button(context, BUTTON_PLUS, 80ms, fidget_gap);
        pbf_press_dpad(context, DPAD_LEFT, 80ms, 1000ms);
        context.wait_for_all_requests();
        if (time_and_place_showing(env, context)){
            env.log("The \"time and place\" box is up now.", COLOR_BLUE);
        }else{
            env.log("Still no \"time and place\" box after + then Left. Going on; the player may "
                "fidget. Check the Explorer Kit is on Left in the + menu.", COLOR_ORANGE);
        }
    }
    if (zoomed){
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 2000ms);
        context.wait_for_all_requests();
    }
}

//  The A presses after turning and before the timed A (a cry, or longer dialogue).
//  They are spaced gap_seconds apart, and the timed A comes gap_seconds after the last.
struct LeadInPresses{
    uint8_t count = 0;
    double gap_seconds = 0;
    bool active() const{
        return count > 0 && gap_seconds > 0;
    }
    double seconds() const{
        return active() ? count * gap_seconds : 0;
    }
};

static void press_lead_in(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const LeadInPresses& lead_in, StaticRngOverlay& ui
){
    if (!lead_in.active()){
        return;
    }
    WallClock start = current_time();
    for (uint8_t c = 0; c < lead_in.count; c++){
        context.wait_until(at_seconds(start, c * lead_in.gap_seconds));
        pbf_press_button(context, BUTTON_A, 80ms, 0ms);
        context.wait_for_all_requests();
        ui.phase.set_text("A press " + std::to_string(c + 1) + " of "
            + std::to_string(lead_in.count) + " done");
    }
    env.log("Pressed A " + std::to_string(lead_in.count) + " time(s) before the timed A, "
        + tostr_fixed(lead_in.gap_seconds, 1) + " s apart. The timed A follows in "
        + tostr_fixed(lead_in.gap_seconds, 1) + " s.");
}

//  After turning: hold Up to walk to the encounter (Palkia, Arceus). 0 skips it.
//  For the first "mash_seconds", A is also pressed every 0.4 s while Up stays held
//  (Arceus), always stopping 2 s or more before the hold ends so a stray A cannot be
//  the timed one.
static constexpr Milliseconds MASH_A_HOLD = 80ms;
static constexpr Milliseconds MASH_A_GAP = 320ms;
static constexpr double MASH_A_STOP_BEFORE_END = 2.0;
static void hold_up(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    double seconds, double mash_seconds, StaticRngOverlay& ui
){
    if (seconds <= 0){
        return;
    }
    int64_t total_ms = (int64_t)(seconds * 1000 + 0.5);
    int64_t mash_ms = std::min(
        (int64_t)(mash_seconds * 1000 + 0.5),
        total_ms - (int64_t)(MASH_A_STOP_BEFORE_END * 1000)
    );
    if (mash_ms <= 0){
        env.log("Holding Up for " + tostr_fixed(seconds, 1) + " s before the A presses.");
        ui.phase.set_text("Holding Up " + tostr_fixed(seconds, 1) + " s");
        pbf_press_dpad(context, DPAD_UP, Milliseconds(total_ms), 0ms);
        context.wait_for_all_requests();
        return;
    }
    env.log("Holding Up for " + tostr_fixed(seconds, 1) + " s, mashing A for the first "
        + tostr_fixed((double)mash_ms / 1000, 1) + " s.");
    ui.phase.set_text("Holding Up " + tostr_fixed(seconds, 1) + " s, mashing A");
    const int64_t cycle_ms = (MASH_A_HOLD + MASH_A_GAP).count();
    int64_t cycles = mash_ms / cycle_ms;
    for (int64_t c = 0; c < cycles; c++){
        pbf_controller_state(context, BUTTON_A, DPAD_UP, {0, 0}, {0, 0}, MASH_A_HOLD);
        pbf_controller_state(context, BUTTON_NONE, DPAD_UP, {0, 0}, {0, 0}, MASH_A_GAP);
    }
    int64_t rest_ms = total_ms - cycles * cycle_ms;
    if (rest_ms > 0){
        pbf_controller_state(context, BUTTON_NONE, DPAD_UP, {0, 0}, {0, 0}, Milliseconds(rest_ms));
    }
    context.wait_for_all_requests();
    env.log("Pressed A " + std::to_string(cycles) + " time(s) while holding Up.");
}

//  The timed A, plus back-up presses right after it (80 ms down, 100 ms up),
//  in case the first is not taken. The first stays on the aimed moment.
static constexpr Milliseconds TIMED_A_HOLD = 80ms;
static constexpr Milliseconds TIMED_A_GAP = 100ms;
static void press_timed_a(ProControllerContext& context, uint8_t count){
    if (count < 1){
        count = 1;
    }
    for (uint8_t c = 0; c < count; c++){
        pbf_press_button(context, BUTTON_A, TIMED_A_HOLD, c + 1 < count ? TIMED_A_GAP : 0ms);
    }
    context.wait_for_all_requests();
}

//  One fast-advance round in the Pokedex: zoom off, clear dialogue, open the
//  menu on the Pokedex, switch to the game Pokedex, press Down "scrolls" times,
//  close it, stop the fidget and zoom back in.
static void dex_fast_advance_round(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    uint64_t scrolls, Milliseconds scroll_gap, StaticEncounterRng::DexSwitch dex_switch,
    Milliseconds fidget_gap, bool zoomed
){
    using DexSwitch = StaticEncounterRng::DexSwitch;
    //  Zoom off (double Home) so the menu can be used, back on afterwards.
    if (zoomed){
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 1200ms);
    }
    //  Clear any dialogue.
    pbf_press_button(context, BUTTON_A, 80ms, 600ms);
    pbf_press_button(context, BUTTON_A, 80ms, 600ms);
    pbf_press_button(context, BUTTON_X, 80ms, 1500ms);
    context.wait_for_all_requests();
    //  The menu remembers its cursor, so find the selected tile
    //  and move to the Pokedex (row 0, column 0) before pressing A.
    if (!select_menu_tile(env, context, 0, 0)){
        pbf_press_button(context, BUTTON_B, 80ms, 1000ms);
        context.wait_for_all_requests();
        throw UserSetupError(env.logger(),
            "Could not find the Pokedex tile in the X menu, so the fast advance stopped "
            "rather than open the wrong menu. Make sure the X menu shows the usual 4x2 tiles.");
    }
    pbf_press_button(context, BUTTON_A, 80ms, 3000ms);
    switch (dex_switch){
    case DexSwitch::L:      pbf_press_button(context, BUTTON_L, 80ms, 1500ms); break;
    case DexSwitch::R:      pbf_press_button(context, BUTTON_R, 80ms, 1500ms); break;
    case DexSwitch::ZL:     pbf_press_button(context, BUTTON_ZL, 80ms, 1500ms); break;
    case DexSwitch::ZR:     pbf_press_button(context, BUTTON_ZR, 80ms, 1500ms); break;
    case DexSwitch::PLUS:   pbf_press_button(context, BUTTON_PLUS, 80ms, 1500ms); break;
    case DexSwitch::MINUS:  pbf_press_button(context, BUTTON_MINUS, 80ms, 1500ms); break;
    case DexSwitch::Y:      pbf_press_button(context, BUTTON_Y, 80ms, 1500ms); break;
    case DexSwitch::LEFT:   pbf_press_dpad(context, DPAD_LEFT, 80ms, 1500ms); break;
    case DexSwitch::RIGHT:  pbf_press_dpad(context, DPAD_RIGHT, 80ms, 1500ms); break;
    default: break;
    }
    for (uint64_t c = 0; c < scrolls; c++){
        pbf_press_dpad(context, DPAD_DOWN, 80ms, scroll_gap);
    }
    pbf_press_button(context, BUTTON_B, 80ms, 2000ms);
    pbf_press_button(context, BUTTON_B, 80ms, 2000ms);
    //  Explorer Kit (+ then Left) to stop the fidget.
    pbf_press_button(context, BUTTON_PLUS, 80ms, fidget_gap);
    pbf_press_dpad(context, DPAD_LEFT, 80ms, 1000ms);
    if (zoomed){
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 2000ms);
    }
    context.wait_for_all_requests();
}

//  What one fast-advance round gives is a fixed part (opening and closing the
//  menu and the Pokedex) plus a part per Down press, not a rate per press: in
//  one run 1 press gave 319, 4 gave 410, 6 gave 485, 27 gave 1078 and 77 gave
//  2577, about 300 + 30 a press. Both parts are learned from the rounds so far,
//  leaning towards giving more, since overshooting loses the target.
struct DexRoundModel{
    static constexpr double PRIOR_ROUND = 320;
    static constexpr double PRIOR_PER_PRESS = 45;
    std::vector<std::pair<double, double>> rounds_seen;    //  (presses, gained from the Pokedex)
    double round_cost = PRIOR_ROUND;
    double per_press = PRIOR_PER_PRESS;

    void add(double presses, double gained){
        rounds_seen.emplace_back(presses, gained);
        size_t n = rounds_seen.size();
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (const auto& r : rounds_seen){
            sx += r.first;
            sy += r.second;
            sxx += r.first * r.first;
            sxy += r.first * r.second;
        }
        double denom = (double)n * sxx - sx * sx;
        double slope = 0;
        if (n >= 2 && denom > 1e-9){
            slope = ((double)n * sxy - sx * sy) / denom;
        }else{
            //  One round (or all with the same presses): take it all as per
            //  press, which over-predicts together with the prior fixed part.
            slope = sy / sx;
        }
        per_press = std::max(slope, 5.0);
        //  The fixed part: the most any round gave beyond its presses, and
        //  never under the prior, since a 1-press round has given 319.
        double fixed = PRIOR_ROUND;
        for (const auto& r : rounds_seen){
            fixed = std::max(fixed, r.second - per_press * r.first);
        }
        round_cost = fixed;
    }
};

//  Turn and press A at the given moments, or just report them on a dry run.
static void turn_and_press(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    WallClock turn_at, WallClock press_at, ShortcutDirection direction, bool dry_run,
    const LeadInPresses& lead_in, const PrepPresses& prep, double hold_up_seconds,
    double mash_a_seconds, uint8_t timed_a_presses, StaticRngOverlay& ui
){
    if (current_time() > turn_at){
        double late = std::chrono::duration<double>(current_time() - turn_at).count();
        env.log("Running " + tostr_fixed(late, 3) + "s late for the press. It may land "
            "on a later advance.", COLOR_ORANGE);
    }
    ui.countdown.set_countdown(press_at);
    if (dry_run){
        ui.phase.set_text("Dry run: no buttons");
        context.wait_until(press_at);
        env.log("Dry run: A would have been pressed now.", COLOR_BLUE);
        ui.countdown.set_text("Final A: dry run, not pressed", COLOR_YELLOW);
        return;
    }
    context.wait_until(turn_at);
    ui.phase.set_text("Clearing dialogue, then turning");
    run_prep(env, context, prep);
    context.wait_until(at_seconds(turn_at, prep.seconds()));
    turn(context, direction);
    context.wait_for_all_requests();
    ui.phase.set_text("Turned");
    hold_up(env, context, hold_up_seconds, mash_a_seconds, ui);
    press_lead_in(env, context, lead_in, ui);
    context.wait_until(press_at);
    press_timed_a(context, timed_a_presses);
    ui.countdown.set_text("Final A pressed", COLOR_GREEN);
}

//
//  Timeline mode (Arceus), after Project_Xs's "Timeline" button:
//
//  The Pokemon only appears when a cutscene starts, and from then on its blinks
//  use the RNG as well as the player's. Project_Xs handles this by starting a
//  "timeline" "buffer" advances before the target: it counts 10 more player
//  ticks (11 in all), the cutscene A is pressed, and from then on it simulates
//  the player's blinks (one RNG call each tick) and the Pokemon's blinks (one
//  call each, the next one rangefloat(3, 12) + 0.285 s later, drawn from that
//  call; the first gap is drawn right after the A). Every blink counts one
//  advance, and the final A goes in when the count reaches the target minus
//  the A press delay. All of that is fixed by the seed, so it is worked out
//  here ahead of time and the final A is pressed on the clock.
//
struct TimelinePlan{
    uint64_t target = 0;
    uint64_t buffer = 0;            //  timeline starts at target - buffer (227 for Arceus)
    uint64_t final_advance = 0;     //  the count the final A is aimed at (target - delay)
    PrepPresses prep;               //  zoom off and dialogue clear before the walk
    double flute_walk_seconds = 0;  //  Up from the re-find spot to the flute prompt
    uint8_t flute_a_presses = 0;    //  A presses at the flute prompt (show Yes/No, pick Yes)
    double flute_seconds = 0;       //  how long all of that takes
    double up_only_seconds = 0;     //  no mashing for this long before the final A
    double latency_seconds = 0;
    uint8_t timed_a_presses = 1;
    uint8_t backup_a_presses = 0;   //  extra A presses right after the final A, in case it is missed
    double backup_spacing_seconds = 0.1;    //  start to start, final A and backups
    bool measured_model = false;    //  the Measured blink model instead of Project_Xs's
    bool dry_run = false;
};
static constexpr size_t TIMELINE_COUNTDOWN_TICKS = 11;  //  the arming tick plus 10 to 1
static constexpr double TIMELINE_POKEMON_MIN = 3;
static constexpr double TIMELINE_POKEMON_MAX = 12;
static constexpr double TIMELINE_POKEMON_EXTRA = 0.285;
static constexpr Milliseconds FLUTE_A_GAP = 1500ms;
static constexpr double FLUTE_MARGIN_SECONDS = 3;
//  The fastest A repeat the codebase's own mashing uses: 40 ms held, 24 ms released.
static constexpr Milliseconds BACKUP_A_RELEASE = 24ms;
static constexpr double BACKUP_A_MIN_SPACING = 0.064;
//  The timeline's fixed settings (no longer options), as on a shiny Arceus run:
//  walk Up 5 s to the flute prompt and press A twice (bring up Yes/No,
//  pick Yes), stop mashing A 15 s before the final A, then 2 backup A presses
//  0.1 s apart. The Measured blink model is always used.
static constexpr double TIMELINE_FLUTE_WALK_SECONDS = 5.0;
static constexpr uint8_t TIMELINE_FLUTE_A_PRESSES = 2;
static constexpr double TIMELINE_UP_ONLY_SECONDS = 15.0;
static constexpr uint8_t TIMELINE_BACKUP_PRESSES = 2;
static constexpr double TIMELINE_BACKUP_SPACING_SECONDS = 0.1;
//  Fix 2 (safeguard): how far the final A presses may finish from the plan.
static constexpr double TIMELINE_FINISH_TOLERANCE_SECONDS = 0.5;

//  How the blinks after the cutscene A are counted.
struct TimelineBlinkParams{
    const char* name;
    bool cutscene_a_call;   //  the cutscene A makes one RNG call
    double player_pause;    //  no player ticks for this long after the cutscene A (s)
    double gap_min;         //  the Pokemon's blink gaps, spread evenly between these (s)
    double gap_max;
};
//  Project_Xs: rangefloat(3, 12) + 0.285 s between the Pokemon's blinks.
static const TimelineBlinkParams TIMELINE_PROJECT_XS{
    "Project_Xs", true, 0.0,
    TIMELINE_POKEMON_MIN + TIMELINE_POKEMON_EXTRA, TIMELINE_POKEMON_MAX + TIMELINE_POKEMON_EXTRA
};
//  Fitted to 6 Arceus catches (5 to fit, the 6th predicted ahead of
//  time), with the encounter's delay of 133: the only model left of about 157,000 tried.
static const TimelineBlinkParams TIMELINE_MEASURED{"Measured", false, 3.0, 3.7, 13.9};

struct TimelineSim{
    std::vector<double> times;      //  [i]: seconds after the cutscene A when the count reaches cutscene + 1 + i
    std::vector<bool> pokemon;      //  [i]: that one is a Pokemon blink
};
static TimelineSim simulate_timeline(
    const Xorshift128State& state, uint64_t cutscene_count,
    double first_player_tick, double tick, const TimelineBlinkParams& model, size_t events
){
    Xorshift128 rng(state);
    rng.advance(cutscene_count);
    if (model.cutscene_a_call){
        rng.next();
    }
    auto pokemon_gap = [&rng, &model](){
        double t = (double)(rng.next() & 0x7fffff) / 8388607.0;
        return t * model.gap_min + (1 - t) * model.gap_max;
    };
    double pokemon_next = pokemon_gap();
    double player_next = first_player_tick;
    while (player_next < model.player_pause){
        player_next += tick;
    }
    TimelineSim sim;
    sim.times.reserve(events);
    sim.pokemon.reserve(events);
    while (sim.times.size() < events){
        if (player_next <= pokemon_next){
            sim.times.emplace_back(player_next);
            sim.pokemon.emplace_back(false);
            rng.next();
            player_next += tick;
        }else{
            sim.times.emplace_back(pokemon_next);
            sim.pokemon.emplace_back(true);
            pokemon_next += pokemon_gap();
        }
    }
    return sim;
}
//  The count the final A goes in before, when pressed "seconds" after the cutscene A.
static uint64_t timeline_final_count(const TimelineSim& sim, uint64_t cutscene_count, double seconds){
    return cutscene_count + 1 + (uint64_t)(
        std::upper_bound(sim.times.begin(), sim.times.end(), seconds) - sim.times.begin()
    );
}

static double timeline_flute_seconds(const PrepPresses& prep, double walk_seconds, uint8_t a_presses){
    return prep.seconds() + walk_seconds + 0.5
        + a_presses * std::chrono::duration<double>(80ms + FLUTE_A_GAP).count();
}

static void run_timeline(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkRecovery& recovery, const BlinkRecoveryConfig& config,
    RngStateDisplay& state_display, StaticRngOverlay& ui,
    const TimelinePlan& plan
){
    double tick = recovery.clock.tick_seconds / (double)recovery.clock.npcs;
    if (plan.target <= plan.buffer){
        throw UserSetupError(env.logger(),
            "Timeline: the target (" + std::to_string(plan.target) + ") is not past the timeline buffer ("
            + std::to_string(plan.buffer) + ")."
        );
    }
    uint64_t start = plan.target - plan.buffer;
    double flute_lead = plan.flute_seconds + FLUTE_MARGIN_SECONDS;

    //  Keep re-anchoring on the player's blinks until the flute walk has to start.
    hold_and_reanchor(
        env, context, watchers, callbacks, recovery, config,
        start, flute_lead + plan.latency_seconds + tick / 2, state_display
    );

    //  When the counter reaches "start", and the cutscene A 11 ticks later.
    WallClock start_at = recovery.clock.time_of_advance(start);
    WallClock cutscene_at = start_at + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(tick * (double)TIMELINE_COUNTDOWN_TICKS)
    );
    uint64_t cutscene_count = recovery.clock.advance_at(cutscene_at);

    //  Simulate the timeline from the cutscene A, as Project_Xs does.
    if (plan.final_advance <= cutscene_count + 1){
        throw UserSetupError(env.logger(),
            "Timeline: the final A (advance " + std::to_string(plan.final_advance)
            + ") is not after the cutscene A (advance " + std::to_string(cutscene_count)
            + "). Raise Start the Sequence At or lower the delay."
        );
    }
    const TimelineBlinkParams& model = plan.measured_model ? TIMELINE_MEASURED : TIMELINE_PROJECT_XS;
    const TimelineBlinkParams& other = plan.measured_model ? TIMELINE_PROJECT_XS : TIMELINE_MEASURED;
    double first_player_tick = std::chrono::duration<double>(
        recovery.clock.time_of_advance(cutscene_count + 1) - cutscene_at
    ).count();
    size_t needed = (size_t)(plan.final_advance - cutscene_count);
    TimelineSim sim = simulate_timeline(
        recovery.state, cutscene_count, first_player_tick, tick, model, needed
    );
    size_t pokemon_blinks = (size_t)std::count(sim.pokemon.begin(), sim.pokemon.end(), true);
    //  Like every other final A here: between the count before and the count itself.
    double final_offset = (sim.times[needed - 2] + sim.times[needed - 1]) / 2;

    //  Where the other model says this final A lands, for comparing the two on each catch.
    {
        TimelineSim other_sim = simulate_timeline(
            recovery.state, cutscene_count, first_player_tick, tick, other, needed + 60
        );
        uint64_t other_final = timeline_final_count(other_sim, cutscene_count, final_offset);
        uint64_t delay = plan.target - plan.final_advance;
        env.log("Timeline predictions for this final A (delay " + std::to_string(delay) + "): "
            + model.name + " model (used): encounter at " + std::to_string(plan.final_advance + delay)
            + " (final A count " + std::to_string(plan.final_advance) + "); "
            + other.name + " model: encounter at " + std::to_string(other_final + delay)
            + " (final A count " + std::to_string(other_final) + "). Target "
            + std::to_string(plan.target) + ".", COLOR_BLUE);
    }
    WallDuration latency = std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(plan.latency_seconds)
    );
    WallClock final_at = cutscene_at + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(final_offset)
    ) - latency;
    WallClock cutscene_press = cutscene_at - latency;
    WallClock flute_at = start_at - std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(flute_lead)
    );

    env.log("Timeline (" + std::string(model.name) + " blink model): starts at advance " + std::to_string(start) + " (target - "
        + std::to_string(plan.buffer) + "), cutscene A " + std::to_string(TIMELINE_COUNTDOWN_TICKS)
        + " ticks later at advance " + std::to_string(cutscene_count) + ", final A at timeline count "
        + std::to_string(plan.final_advance) + ", " + tostr_fixed(final_offset, 1)
        + " s after the cutscene A (" + std::to_string(pokemon_blinks) + " Pokemon blinks on the way).",
        COLOR_BLUE);

    //  Up is held from the cutscene A through the final A, mashing A until
    //  "up_only_seconds" before the final A.
    double up_total = final_offset - 0.08;
    double mash = up_total - plan.up_only_seconds;
    if (mash < 0){
        env.log("Timeline: Up Only Before the Final A (" + tostr_fixed(plan.up_only_seconds, 1)
            + " s) is longer than the walk (" + tostr_fixed(up_total, 1) + " s), so there is no mashing.",
            COLOR_ORANGE);
        mash = 0;
    }
    env.log("Timeline: after the cutscene A, hold Up " + tostr_fixed(up_total, 1)
        + " s and through the final A, mashing A for the first " + tostr_fixed(mash, 1) + " s.", COLOR_BLUE);

    ui.countdown.set_countdown(final_at);
    if (current_time() > flute_at){
        env.log("Running " + tostr_fixed(std::chrono::duration<double>(current_time() - flute_at).count(), 1)
            + " s late for the flute walk.", COLOR_ORANGE);
    }
    if (plan.dry_run){
        ui.phase.set_text("Dry run: no buttons");
        context.wait_until(cutscene_press);
        env.log("Dry run: the cutscene A would have been pressed now.", COLOR_BLUE);
        context.wait_until(final_at);
        env.log("Dry run: the final A would have been pressed now.", COLOR_BLUE);
        ui.countdown.set_text("Final A: dry run, not pressed", COLOR_YELLOW);
        return;
    }

    //  The flute: zoom off, clear dialogue, walk Up to the prompt, answer it.
    context.wait_until(flute_at);
    ui.phase.set_text("Walking to the flute prompt");
    run_prep(env, context, plan.prep);
    pbf_press_dpad(context, DPAD_UP, Milliseconds((int64_t)(plan.flute_walk_seconds * 1000 + 0.5)), 500ms);
    for (uint8_t c = 0; c < plan.flute_a_presses; c++){
        pbf_press_button(context, BUTTON_A, 80ms, FLUTE_A_GAP);
    }
    context.wait_for_all_requests();
    env.log("Timeline: walked Up " + tostr_fixed(plan.flute_walk_seconds, 1) + " s and pressed A "
        + std::to_string(plan.flute_a_presses) + " time(s) at the flute prompt.");
    if (current_time() > cutscene_press){
        env.log("Running " + tostr_fixed(std::chrono::duration<double>(current_time() - cutscene_press).count(), 2)
            + " s late for the cutscene A.", COLOR_ORANGE);
    }

    //  The cutscene A, then Up held without a break, mashing A at first, up to and
    //  through the final A. It is all queued back to back so Up never lets go,
    //  and the final A starts exactly "final_offset" after the cutscene A.
    ui.phase.set_text("Timeline: waiting for the cutscene A");
    context.wait_until(cutscene_press);
    pbf_controller_state(context, BUTTON_A, DPAD_UP, {0, 0}, {0, 0}, 80ms);
    const int64_t cycle_ms = (MASH_A_HOLD + MASH_A_GAP).count();
    int64_t up_ms = (int64_t)(up_total * 1000 + 0.5);
    int64_t cycles = std::min((int64_t)(mash * 1000) / cycle_ms, up_ms / cycle_ms);
    for (int64_t c = 0; c < cycles; c++){
        pbf_controller_state(context, BUTTON_A, DPAD_UP, {0, 0}, {0, 0}, MASH_A_HOLD);
        pbf_controller_state(context, BUTTON_NONE, DPAD_UP, {0, 0}, {0, 0}, MASH_A_GAP);
    }
    int64_t rest_ms = up_ms - cycles * cycle_ms;
    if (rest_ms > 0){
        pbf_controller_state(context, BUTTON_NONE, DPAD_UP, {0, 0}, {0, 0}, Milliseconds(rest_ms));
    }
    //  The final A and its backups, start to start "backup_spacing" apart: held for
    //  all but the 24 ms release the codebase's own A mashing uses (at most 80 ms).
    uint8_t finals = (uint8_t)(1 + plan.backup_a_presses);
    Milliseconds spacing((int64_t)(plan.backup_spacing_seconds * 1000 + 0.5));
    Milliseconds final_hold = std::min<Milliseconds>(TIMED_A_HOLD, spacing - BACKUP_A_RELEASE);
    for (uint8_t c = 0; c < finals; c++){
        pbf_controller_state(context, BUTTON_A, DPAD_UP, {0, 0}, {0, 0}, final_hold);
        if (c + 1 < finals){
            pbf_controller_state(context, BUTTON_NONE, DPAD_UP, {0, 0}, {0, 0}, spacing - final_hold);
        }
    }
    ui.phase.set_text("Timeline: holding Up, mashing A " + tostr_fixed(mash, 0) + " s");
    env.log("Timeline: pressed the cutscene A. Holding Up through the final A, mashing A "
        + std::to_string(cycles) + " time(s) first.");
    context.wait_for_all_requests();
    ui.countdown.set_text("Final A pressed", COLOR_GREEN);
    ui.status.set_text("Finish the dialogue and catch it");

    //  Fix 2 (safeguard): the presses above are queued back to back, so if the queue
    //  is cut (a cancel drops what the controller holds) everything after runs early.
    //  Check that the last of them finished when planned.
    {
        WallClock planned_end = final_at + (finals - 1) * spacing + final_hold;
        double off = std::chrono::duration<double>(current_time() - planned_end).count();
        if (std::abs(off) > TIMELINE_FINISH_TOLERANCE_SECONDS){
            std::string when = tostr_fixed(std::abs(off), 1) + " s " + (off < 0 ? "early" : "late");
            env.log("Timeline: the final A presses finished " + when + " (planned within "
                + tostr_fixed(TIMELINE_FINISH_TOLERANCE_SECONDS, 1) + " s). The press queue was cut "
                "or held up, so this run does not count; whatever you catch says nothing about "
                "the timing.", COLOR_ORANGE);
            ui.countdown.set_text("Final A " + when + ": run doesn't count", COLOR_ORANGE);
            ui.status.set_text("Press queue cut: this run doesn't count", COLOR_ORANGE);
        }else{
            env.log("Timeline: the final A presses finished on time (" + tostr_fixed(off, 2)
                + " s from the plan).", COLOR_BLUE);
        }
    }

    env.log("Pressed the final A at timeline count " + std::to_string(plan.final_advance)
        + (plan.backup_a_presses > 0
            ? ", then " + std::to_string(plan.backup_a_presses) + " backup A press(es) "
                + tostr_fixed(plan.backup_spacing_seconds, 3) + " s apart, still holding Up"
            : std::string())
        + ". Target " + std::to_string(plan.target) + ". Take it from here: finish the dialogue "
        "and catch it. " + (plan.measured_model
            ? "Measured blink model: keep Extra Encounter Offset at 0. If it misses, note which "
              "advance you got; the predictions above show what each model expected."
            : "If it is early or late, change the A press delay as with Project_Xs."),
        COLOR_BLUE);
}

static void put_switch_to_sleep(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Putting the Switch to sleep.", COLOR_BLUE);
    pbf_press_button(context, BUTTON_HOME, 1500ms, 1500ms);   //  hold: quick settings, Sleep Mode first
    pbf_press_button(context, BUTTON_A, 80ms, 1000ms);
    context.wait_for_all_requests();
}

void StaticEncounterRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    try{
        run_rng(env, context);
    }catch (OperationCancelledException&){
        //  Stopped: take the advance and countdown off the video.
        m_rng_overlay.reset();
        throw;
    }catch (...){
        m_rng_overlay.reset();
        if (SLEEP_WHEN_DONE){
            try{
                put_switch_to_sleep(env, context);
            }catch (...){}
        }
        throw;
    }
    if (SLEEP_WHEN_DONE){
        put_switch_to_sleep(env, context);
    }
}

//  Automatic Eye Box: spots the player's eye from its blinks. A blink is a small
//  patch that changes for a moment (about 0.1 s) and then goes back to how it
//  was, while everything around it stays still. Steady noise is below each
//  patch's own noise level, and big changes (the player fidgeting, the camera
//  moving) cover too much of the screen to count. Works on any picture size and
//  zoomed or not: it only looks for that short, small, reverting change.
class EyeBlinkSpotter{
public:
    struct Candidate{
        double x = 0;       //  centre, in region pixels
        double y = 0;
        double width = 0;   //  extent of the changing patch, in region pixels
        double height = 0;
        size_t blinks = 0;
        double distance = 0;    //  from the point given to candidates()
    };

    //  width x height: the region watched, in pixels. cell: pixels per side of
    //  the squares the region is averaged over.
    EyeBlinkSpotter(size_t width, size_t height, size_t cell)
        : m_width(width), m_height(height), m_cell(cell)
        , m_cols(width / cell), m_rows(height / cell)
    {}

    //  luma: width * height bytes, row by row. t in seconds, increasing.
    void add_frame(double t, const std::vector<uint8_t>& luma){
        Frame frame;
        frame.t = t;
        frame.cells.assign(m_cols * m_rows, 0.f);
        const float area = (float)(m_cell * m_cell);
        for (size_t r = 0; r < m_rows; r++){
            for (size_t y = r * m_cell; y < (r + 1) * m_cell; y++){
                const uint8_t* row = luma.data() + y * m_width;
                for (size_t c = 0; c < m_cols; c++){
                    uint32_t sum = 0;
                    const uint8_t* ptr = row + c * m_cell;
                    for (size_t x = 0; x < m_cell; x++){
                        sum += ptr[x];
                    }
                    frame.cells[r * m_cols + c] += (float)sum;
                }
            }
        }
        for (float& value : frame.cells){
            value /= area;
        }
        m_frames.push_back(std::move(frame));
        evaluate();
    }

    size_t blink_count() const{
        return m_blinks.size();
    }
    //  Blinks seen within radius (region pixels) of (x, y).
    size_t blinks_near(double x, double y, double radius) const{
        size_t count = 0;
        for (const Blink& blink : m_blinks){
            double dx = blink.x - x;
            double dy = blink.y - y;
            if (std::sqrt(dx * dx + dy * dy) <= radius){
                count++;
            }
        }
        return count;
    }

    //  Groups the blinks by place. Places that blinked at least twice, at
    //  blink-like gaps, come first, nearest (cx, cy) first.
    std::vector<Candidate> candidates(double cx, double cy) const{
        std::vector<std::vector<const Blink*>> groups;
        for (const Blink& blink : m_blinks){
            bool placed = false;
            for (std::vector<const Blink*>& group : groups){
                const Blink& first = *group[0];
                double dx = blink.x - first.x;
                double dy = blink.y - first.y;
                if (std::sqrt(dx * dx + dy * dy) <= GROUP_RADIUS_CELLS * (double)m_cell){
                    group.push_back(&blink);
                    placed = true;
                    break;
                }
            }
            if (!placed){
                groups.push_back({&blink});
            }
        }
        std::vector<Candidate> ret;
        for (const std::vector<const Blink*>& group : groups){
            if (group.size() < 2){
                continue;
            }
            //  Something that "blinks" every second or so is a flicker, not an eye.
            size_t quick = 0;
            for (size_t c = 1; c < group.size(); c++){
                if (group[c]->t - group[c - 1]->t < MIN_BLINK_GAP_SECONDS){
                    quick++;
                }
            }
            if (quick * 3 > group.size() - 1){
                continue;
            }
            Candidate candidate;
            double weight = 0;
            double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
            for (const Blink* blink : group){
                candidate.x += blink->x * blink->strength;
                candidate.y += blink->y * blink->strength;
                weight += blink->strength;
                x0 = std::min(x0, blink->x0);
                y0 = std::min(y0, blink->y0);
                x1 = std::max(x1, blink->x1);
                y1 = std::max(y1, blink->y1);
            }
            candidate.x /= weight;
            candidate.y /= weight;
            candidate.width = x1 - x0;
            candidate.height = y1 - y0;
            candidate.blinks = group.size();
            double dx = candidate.x - cx;
            double dy = candidate.y - cy;
            candidate.distance = std::sqrt(dx * dx + dy * dy);
            ret.push_back(candidate);
        }
        std::sort(ret.begin(), ret.end(), [](const Candidate& a, const Candidate& b){
            return a.distance < b.distance;
        });
        return ret;
    }

private:
    //  Frames this long either side of a frame, skipping the closest
    //  BASELINE_GAP, show how the patch looks with the eye open.
    static constexpr double BASELINE_GAP_SECONDS = 0.25;
    static constexpr double BASELINE_SECONDS = 0.35;
    //  A cell must move at least this much (0-255), and well above its own noise.
    static constexpr float MIN_CHANGE = 8.f;
    static constexpr float NOISE_FACTOR = 4.f;
    //  A patch of more changed cells than this, or spread wider than this, is
    //  not a blink. Changed cells this close (both eyes) are one patch.
    static constexpr size_t MAX_CELLS = 60;
    static constexpr size_t MAX_SPAN_CELLS = 18;
    static constexpr size_t LINK_CELLS = 4;
    //  A frame with more than 1 in this many cells changed is ignored.
    static constexpr size_t MAX_CHANGED_SHARE = 5;
    //  Changes this close in time and place are the same blink.
    static constexpr double SAME_BLINK_SECONDS = 0.5;
    static constexpr double GROUP_RADIUS_CELLS = 7;
    static constexpr double MIN_BLINK_GAP_SECONDS = 1.5;

    struct Frame{
        double t = 0;
        std::vector<float> cells;
    };
    struct Blink{
        double t = 0;
        double x = 0;   //  strength-weighted centre, region pixels
        double y = 0;
        double x0 = 0;  //  changed area, region pixels
        double y0 = 0;
        double x1 = 0;
        double y1 = 0;
        double strength = 0;
    };

    //  Looks at the frames that now have a full baseline on both sides.
    void evaluate(){
        while (m_next < m_frames.size()){
            double tm = m_frames[m_next].t;
            if (m_frames.back().t < tm + BASELINE_GAP_SECONDS + BASELINE_SECONDS){
                break;
            }
            evaluate_frame(m_next);
            m_next++;
        }
        //  Drop the frames no longer needed as a "before" baseline.
        while (m_next > 0 && m_frames.size() > 1
            && m_frames.front().t < m_frames[m_next].t - BASELINE_GAP_SECONDS - BASELINE_SECONDS - 0.05
        ){
            m_frames.pop_front();
            m_next--;
        }
    }

    void evaluate_frame(size_t index){
        const Frame& frame = m_frames[index];
        const double tm = frame.t;
        std::vector<const Frame*> before;
        std::vector<const Frame*> after;
        for (const Frame& other : m_frames){
            double dt = other.t - tm;
            if (dt <= -BASELINE_GAP_SECONDS && dt >= -BASELINE_GAP_SECONDS - BASELINE_SECONDS){
                before.push_back(&other);
            }else if (dt >= BASELINE_GAP_SECONDS && dt <= BASELINE_GAP_SECONDS + BASELINE_SECONDS){
                after.push_back(&other);
            }
        }
        if (before.size() < 2 || after.size() < 2){
            return;
        }
        const size_t count = m_cols * m_rows;
        std::vector<float> scores(count, 0.f);
        size_t changed = 0;
        for (size_t i = 0; i < count; i++){
            float pre = 0;
            float post = 0;
            for (const Frame* f : before){
                pre += f->cells[i];
            }
            for (const Frame* f : after){
                post += f->cells[i];
            }
            pre /= (float)before.size();
            post /= (float)after.size();
            float noise = 0;
            for (const Frame* f : before){
                noise += std::abs(f->cells[i] - pre);
            }
            for (const Frame* f : after){
                noise += std::abs(f->cells[i] - post);
            }
            noise /= (float)(before.size() + after.size());
            float value = frame.cells[i];
            float score = std::min(std::abs(value - pre), std::abs(value - post)) - std::abs(pre - post);
            float threshold = std::max(MIN_CHANGE, NOISE_FACTOR * noise + 2.f);
            if (score <= threshold){
                continue;
            }
            scores[i] = score;
            changed++;
        }
        //  Most of the picture changing is the camera or a fade, not blinks.
        if (changed == 0 || changed * MAX_CHANGED_SHARE > count){
            return;
        }
        //  Each separate patch is its own blink: grass swaying elsewhere at the
        //  same moment must not drag the eye's position or hide it.
        std::vector<uint8_t> seen(count, 0);
        std::vector<size_t> stack;
        const long cols = (long)m_cols;
        const long rows = (long)m_rows;
        const long link = (long)LINK_CELLS;
        for (size_t start = 0; start < count; start++){
            if (scores[start] <= 0 || seen[start]){
                continue;
            }
            seen[start] = 1;
            stack.assign(1, start);
            size_t cells = 0;
            size_t c0 = m_cols, r0 = m_rows, c1 = 0, r1 = 0;
            double sx = 0, sy = 0, sw = 0;
            while (!stack.empty()){
                size_t i = stack.back();
                stack.pop_back();
                cells++;
                long r = (long)(i / m_cols);
                long c = (long)(i % m_cols);
                c0 = std::min(c0, (size_t)c);
                r0 = std::min(r0, (size_t)r);
                c1 = std::max(c1, (size_t)c);
                r1 = std::max(r1, (size_t)r);
                double w = (double)scores[i];
                sx += ((double)c + 0.5) * (double)m_cell * w;
                sy += ((double)r + 0.5) * (double)m_cell * w;
                sw += w;
                for (long nr = std::max(0L, r - link); nr <= std::min(rows - 1, r + link); nr++){
                    for (long nc = std::max(0L, c - link); nc <= std::min(cols - 1, c + link); nc++){
                        size_t n = (size_t)(nr * cols + nc);
                        if (scores[n] > 0 && !seen[n]){
                            seen[n] = 1;
                            stack.push_back(n);
                        }
                    }
                }
            }
            if (cells > MAX_CELLS || c1 - c0 + 1 > MAX_SPAN_CELLS || r1 - r0 + 1 > MAX_SPAN_CELLS){
                continue;
            }
            Blink blink;
            blink.t = tm;
            blink.x = sx / sw;
            blink.y = sy / sw;
            blink.x0 = (double)(c0 * m_cell);
            blink.y0 = (double)(r0 * m_cell);
            blink.x1 = (double)((c1 + 1) * m_cell);
            blink.y1 = (double)((r1 + 1) * m_cell);
            blink.strength = sw;
            add_blink(blink);
        }
    }

    //  The frames of one blink come in a row: keep the strongest.
    void add_blink(Blink blink){
        for (size_t c = m_blinks.size(); c > 0; c--){
            Blink& earlier = m_blinks[c - 1];
            if (blink.t - earlier.t > SAME_BLINK_SECONDS){
                break;
            }
            double dx = blink.x - earlier.x;
            double dy = blink.y - earlier.y;
            if (std::sqrt(dx * dx + dy * dy) <= GROUP_RADIUS_CELLS * (double)m_cell){
                if (blink.strength > earlier.strength){
                    blink.t = earlier.t;
                    earlier = blink;
                }
                return;
            }
        }
        m_blinks.push_back(blink);
    }

    const size_t m_width;
    const size_t m_height;
    const size_t m_cell;
    const size_t m_cols;
    const size_t m_rows;
    std::deque<Frame> m_frames;
    size_t m_next = 0;
    std::vector<Blink> m_blinks;
};


//  ---------------------------------------------------------------------------
//  Eye locator and zoom-overlay check. Self-contained (frame in, result out),
//  so other blink programs can reuse them:
//
//    std::vector<EyeMatch> locate_eyes(frame, region, eye_template, scales)
//    ZoomOverlayCheck detect_zoom_overlay(frame)
//
//  The eye template is the stock one for the player model,
//  Resources/PokemonBDSP/Rng/BedroomTemplates/Model-N.png (one open eye, 12x28,
//  drawn at the unzoomed size of a 1920x1080 picture).
//  ---------------------------------------------------------------------------

//  A place where the player's two eyes match the template side by side.
struct EyeMatch{
    ImageFloatBox box;      //  Eye Box for the stronger eye, 0-1 of the frame
    double score = 0;       //  the weaker eye's match, -1 to 1 (1 = identical)
    double scale = 0;       //  template scale, 1 = unzoomed at 1080p
    double left_x = 0;      //  eye centres, 0-1 of the frame
    double right_x = 0;
    double y = 0;
};

//  Template scales to try (1 = the template's own size at 1080p).
struct EyeScales{
    double min = 0.8;
    double max = 1.3;
    double step = 0.05;
};
static const EyeScales EYE_SCALES_UNZOOMED{0.80, 1.30, 0.05};
static const EyeScales EYE_SCALES_ZOOMED{1.50, 3.20, 0.10};

struct EyePeak{
    double value;
    int x;
    int y;
};
static void eye_match_peaks(const cv::Mat& result, int tw, int th, std::vector<EyePeak>& out){
    cv::Mat r = result.clone();
    for (int k = 0; k < 12; k++){
        double max_value = 0;
        cv::Point location;
        cv::minMaxLoc(r, nullptr, &max_value, nullptr, &location);
        if (max_value < 0.4){
            break;
        }
        out.push_back(EyePeak{max_value, location.x, location.y});
        cv::Rect clear(location.x - tw, location.y - th / 2, 2 * tw + 1, th + 1);
        clear &= cv::Rect(0, 0, r.cols, r.rows);
        r(clear).setTo(-1.0);
    }
}

//  Matches the eye template and its mirror image at each scale, and pairs up
//  matches at one height about an eye-gap apart: the player's two eyes. Best
//  first, one per place.
static std::vector<EyeMatch> locate_eyes(
    const ImageViewRGB32& frame, const ImageFloatBox& region,
    const ImageViewRGB32& eye_template, const EyeScales& scales
){
    std::vector<EyeMatch> ret;
    const int width = (int)frame.width();
    const int height = (int)frame.height();
    if (width == 0 || height == 0 || eye_template.width() == 0){
        return ret;
    }
    cv::Rect area(
        (int)(region.x * width), (int)(region.y * height),
        (int)(region.width * width), (int)(region.height * height)
    );
    area &= cv::Rect(0, 0, width, height);
    cv::Mat roi;
    cv::cvtColor(to_OpenCV_ref(frame)(area), roi, cv::COLOR_BGRA2BGR);
    cv::Mat base;
    cv::cvtColor(to_OpenCV_ref(eye_template), base, cv::COLOR_BGRA2BGR);
    const double frame_scale = (double)height / 1080.0;

    std::vector<EyeMatch> all;
    for (double s = scales.min; s <= scales.max + 1e-9; s += scales.step){
        double f = s * frame_scale;
        int tw = std::max(3, (int)std::lround(base.cols * f));
        int th = std::max(3, (int)std::lround(base.rows * f));
        if (tw >= roi.cols || th >= roi.rows){
            continue;
        }
        cv::Mat t;
        cv::resize(base, t, cv::Size(tw, th), 0, 0, f < 1 ? cv::INTER_AREA : cv::INTER_LINEAR);
        cv::Mat mirrored;
        cv::flip(t, mirrored, 1);
        std::vector<EyePeak> peaks;
        cv::Mat result;
        cv::matchTemplate(roi, t, result, cv::TM_CCOEFF_NORMED);
        eye_match_peaks(result, tw, th, peaks);
        cv::matchTemplate(roi, mirrored, result, cv::TM_CCOEFF_NORMED);
        eye_match_peaks(result, tw, th, peaks);

        for (size_t i = 0; i < peaks.size(); i++){
            for (size_t j = i + 1; j < peaks.size(); j++){
                const EyePeak& a = peaks[i];
                const EyePeak& b = peaks[j];
                int dx = std::abs(a.x - b.x);
                if (std::abs(a.y - b.y) > 0.25 * th || dx < 1.6 * tw || dx > 3.6 * tw){
                    continue;
                }
                double ax = area.x + a.x + tw / 2.0;
                double bx = area.x + b.x + tw / 2.0;
                double ay = area.y + a.y + th / 2.0;
                double by = area.y + b.y + th / 2.0;
                const bool a_stronger = a.value >= b.value;
                double sx = a_stronger ? ax : bx;
                double sy = a_stronger ? ay : by;
                double box_w = std::max(2.2 * tw, 41 * frame_scale);
                double box_h = std::max(1.0 * th, 53 * frame_scale);
                EyeMatch match;
                match.score = std::min(a.value, b.value);
                match.scale = s;
                match.left_x = std::min(ax, bx) / width;
                match.right_x = std::max(ax, bx) / width;
                match.y = (ay + by) / 2 / height;
                match.box = ImageFloatBox(
                    (sx - box_w / 2) / width, (sy - box_h / 2) / height,
                    box_w / width, box_h / height
                );
                all.push_back(match);
            }
        }
    }
    std::sort(all.begin(), all.end(), [](const EyeMatch& a, const EyeMatch& b){
        return a.score > b.score;
    });
    for (const EyeMatch& match : all){
        double cx = (match.left_x + match.right_x) / 2;
        bool repeat = false;
        for (const EyeMatch& kept : ret){
            double kx = (kept.left_x + kept.right_x) / 2;
            if (std::abs(cx - kx) < 0.03 && std::abs(match.y - kept.y) < 0.04){
                repeat = true;
                break;
            }
        }
        if (!repeat){
            ret.push_back(match);
        }
    }
    return ret;
}


//  The part of the screen searched for the eyes: the middle, where the camera
//  keeps the player, stopping above the dialogue box.
static const ImageFloatBox EYE_SEARCH_REGION(0.25, 0.12, 0.50, 0.68);
//  The weaker eye must match at least this well; below EYE_MATCH_SURE it also
//  needs a blink there.
static constexpr double EYE_MATCH_MIN = 0.62;
static constexpr double EYE_MATCH_SURE = 0.70;
static constexpr size_t EYE_MATCH_FRAMES = 3;
static constexpr size_t EYE_MATCH_CANDIDATES = 4;
static constexpr double EYE_CONFIRM_SECONDS = 15;

void StaticEncounterRng::find_eye_box(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, StaticRngOverlay& ui,
    ScreenZoom zoom
){
    ui.status.set_text("Finding the eye. Keep still.");
    OverlayBoxScope search_box(env.console.overlay(), COLOR_YELLOW, EYE_SEARCH_REGION, "Looking for the eye");
    const std::string template_name = "PokemonBDSP/Rng/BedroomTemplates/Model-"
        + std::to_string(PLAYER_MODEL.model_number()) + ".png";
    ImageRGB32 eye_template(RESOURCE_PATH() + template_name);

    auto fall_back = [&](const std::string& why){
        env.log("EYE NOT FOUND: " + why + " Using the Eye Box from the settings (X "
            + std::to_string((uint16_t)EYE_X) + ", Y " + std::to_string((uint16_t)EYE_Y)
            + "). Check the red box is on your eye.", COLOR_ORANGE);
        ui.status.set_text("EYE NOT FOUND: check the red box!", COLOR_ORANGE);
    };

    //  1. Template match, best of a few frames.
    std::vector<EyeMatch> matches;
    size_t frames = 0;
    WallClock last_frame = WallClock::min();
    const WallClock match_start = current_time();
    while (frames < EYE_MATCH_FRAMES && seconds_since(match_start) < 5){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (!snapshot || snapshot.timestamp == last_frame){
            context.wait_until(current_time() + 20ms);
            continue;
        }
        last_frame = snapshot.timestamp;
        frames++;
        std::vector<EyeMatch> found;
        if (zoom != ScreenZoom::ZOOMED){
            found = locate_eyes(*snapshot.frame, EYE_SEARCH_REGION, eye_template, EYE_SCALES_UNZOOMED);
        }
        if (zoom != ScreenZoom::UNZOOMED){
            std::vector<EyeMatch> zoomed = locate_eyes(*snapshot.frame, EYE_SEARCH_REGION, eye_template, EYE_SCALES_ZOOMED);
            found.insert(found.end(), zoomed.begin(), zoomed.end());
            std::sort(found.begin(), found.end(), [](const EyeMatch& a, const EyeMatch& b){
                return a.score > b.score;
            });
        }
        if (!found.empty() && (matches.empty() || found[0].score > matches[0].score)){
            matches = std::move(found);
        }
        context.wait_until(current_time() + 150ms);
    }
    const double best_seen = matches.empty() ? 0 : matches[0].score;
    while (!matches.empty() && (matches.back().score < EYE_MATCH_MIN || matches.size() > EYE_MATCH_CANDIDATES)){
        matches.pop_back();
    }
    auto describe = [](const EyeMatch& m){
        return "eyes at X " + std::to_string(std::lround(m.left_x * 1920)) + " and "
            + std::to_string(std::lround(m.right_x * 1920)) + ", Y " + std::to_string(std::lround(m.y * 1080))
            + " (match " + tostr_fixed(m.score, 2) + ", scale " + tostr_fixed(m.scale, 2) + ")";
    };
    if (matches.empty()){
        fall_back("no pair of eyes matched the " + template_name + " template (best "
            + tostr_fixed(best_seen, 2) + ", needs " + tostr_fixed(EYE_MATCH_MIN, 2) + ").");
        return;
    }
    for (const EyeMatch& m : matches){
        env.log("Eye template candidate: " + describe(m) + ".", COLOR_BLUE);
    }

    //  2. Confirm with a blink: watch round the candidates for a short, small change.
    double rx0 = 1, ry0 = 1, rx1 = 0, ry1 = 0;
    for (const EyeMatch& m : matches){
        double pad_x = m.box.width;
        double pad_y = m.box.height;
        rx0 = std::min(rx0, m.left_x - pad_x);
        rx1 = std::max(rx1, m.right_x + pad_x);
        ry0 = std::min(ry0, m.y - pad_y);
        ry1 = std::max(ry1, m.y + pad_y);
    }
    rx0 = std::max(0.0, rx0);
    ry0 = std::max(0.0, ry0);
    rx1 = std::min(1.0, rx1);
    ry1 = std::min(1.0, ry1);
    ImageFloatBox watch(rx0, ry0, rx1 - rx0, ry1 - ry0);
    OverlayBoxScope watch_box(env.console.overlay(), COLOR_YELLOW, watch, "Waiting for a blink");
    ui.status.set_text("Eye matched. Waiting for a blink.");

    std::unique_ptr<EyeBlinkSpotter> spotter;
    std::vector<uint8_t> luma;
    size_t frame_width = 0;
    size_t frame_height = 0;
    size_t x0 = 0;
    size_t y0 = 0;
    size_t region_width = 0;
    size_t region_height = 0;
    std::vector<size_t> blinks(matches.size(), 0);
    //  Counts each candidate's blinks. True once the best match has blinked:
    //  grass swaying at a weaker match must not cut the wait short.
    auto count_blinks = [&](){
        for (size_t c = 0; c < matches.size(); c++){
            const EyeMatch& m = matches[c];
            double cx = (m.left_x + m.right_x) / 2 * (double)frame_width - (double)x0;
            double cy = m.y * (double)frame_height - (double)y0;
            double radius = (m.right_x - m.left_x) / 2 * (double)frame_width + m.box.width * (double)frame_width / 2;
            blinks[c] = spotter->blinks_near(cx, cy, radius);
        }
        return blinks[0] > 0;
    };
    const WallClock start = current_time();
    last_frame = WallClock::min();
    while (seconds_since(start) < EYE_CONFIRM_SECONDS){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (!snapshot || snapshot.timestamp == last_frame){
            context.wait_until(current_time() + 10ms);
            continue;
        }
        last_frame = snapshot.timestamp;
        const ImageRGB32& image = *snapshot.frame;
        if (!spotter){
            frame_width = image.width();
            frame_height = image.height();
            x0 = (size_t)(watch.x * (double)frame_width);
            y0 = (size_t)(watch.y * (double)frame_height);
            region_width = std::min(frame_width - x0, (size_t)(watch.width * (double)frame_width));
            region_height = std::min(frame_height - y0, (size_t)(watch.height * (double)frame_height));
            size_t cell = std::max<size_t>(3, (size_t)std::llround(6.0 * (double)frame_height / 1080.0));
            spotter = std::make_unique<EyeBlinkSpotter>(region_width, region_height, cell);
            luma.resize(region_width * region_height);
        }else if (image.width() != frame_width || image.height() != frame_height){
            continue;
        }
        for (size_t y = 0; y < region_height; y++){
            uint8_t* row = luma.data() + y * region_width;
            for (size_t x = 0; x < region_width; x++){
                uint32_t pixel = image.pixel(x0 + x, y0 + y);
                uint32_t r = (pixel >> 16) & 0xff;
                uint32_t g = (pixel >> 8) & 0xff;
                uint32_t b = pixel & 0xff;
                row[x] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
            }
        }
        spotter->add_frame(std::chrono::duration<double>(snapshot.timestamp - start).count(), luma);
        if (count_blinks()){
            break;
        }
    }
    double seconds = seconds_since(start);

    //  3. A blinking candidate wins (best match first); else a sure match alone.
    size_t chosen = matches.size();
    for (size_t c = 0; c < matches.size(); c++){
        if (blinks[c] > 0){
            chosen = c;
            break;
        }
    }
    std::string how;
    if (chosen < matches.size()){
        how = "confirmed by a blink after " + tostr_fixed(seconds, 0) + " s";
    }else if (matches[0].score >= EYE_MATCH_SURE){
        chosen = 0;
        how = "no blink seen in " + tostr_fixed(seconds, 0) + " s, but the match is strong";
    }else{
        fall_back("the best eye match (" + describe(matches[0]) + ") is weak and did not blink in "
            + tostr_fixed(seconds, 0) + " s.");
        return;
    }

    const EyeMatch& eye = matches[chosen];
    uint16_t box_x = (uint16_t)std::clamp<long long>(std::llround(eye.box.x * 1920), 0, 1919);
    uint16_t box_y = (uint16_t)std::clamp<long long>(std::llround(eye.box.y * 1080), 0, 1079);
    uint16_t box_w = (uint16_t)std::clamp<long long>(std::llround(eye.box.width * 1920), 4, 400);
    uint16_t box_h = (uint16_t)std::clamp<long long>(std::llround(eye.box.height * 1080), 4, 400);
    EYE_X.set(box_x);
    EYE_Y.set(box_y);
    EYE_WIDTH.set(box_w);
    EYE_HEIGHT.set(box_h);
    env.log("Found the eye: " + describe(eye) + ", " + how + ". Eye Box set to X "
        + std::to_string(box_x) + ", Y " + std::to_string(box_y) + ", " + std::to_string(box_w)
        + "x" + std::to_string(box_h) + " px (the red box).", COLOR_BLUE);
    ui.status.set_text("Eye found (match " + tostr_fixed(eye.score, 2) + ")", COLOR_GREEN);
}


//  The Switch zoom's overlay. A black bar of button hints ("Zoom", "Cancel",
//  "Lock", Y, X) sits across the top (Switch 1) or the bottom (Switch 2), and
//  a teal border runs round the picture. A dark cave has dark edges too, so a
//  bar counts only with the white hints on it.
struct ZoomOverlayCheck{
    bool top_bar = false;
    bool bottom_bar = false;
    bool border = false;
    bool hint = false;          //  part of a bar or border, not enough to tell
    std::string detail;
};
static bool zoom_dark(uint32_t pixel){
    uint32_t r = (pixel >> 16) & 0xff;
    uint32_t g = (pixel >> 8) & 0xff;
    uint32_t b = pixel & 0xff;
    return r < 55 && g < 55 && b < 55;
}
static bool zoom_white(uint32_t pixel){
    uint32_t r = (pixel >> 16) & 0xff;
    uint32_t g = (pixel >> 8) & 0xff;
    uint32_t b = pixel & 0xff;
    return r > 190 && g > 190 && b > 190;
}
static bool zoom_teal(uint32_t pixel){
    uint32_t r = (pixel >> 16) & 0xff;
    uint32_t g = (pixel >> 8) & 0xff;
    uint32_t b = pixel & 0xff;
    return r < 90 && g > 170 && b > 170;
}
static ZoomOverlayCheck detect_zoom_overlay(const ImageViewRGB32& image){
    const size_t width = image.width();
    const size_t height = image.height();
    auto fraction = [&](double x0, double x1, double y0, double y1, bool (*test)(uint32_t)){
        size_t ys = (size_t)(y0 * (double)height);
        size_t ye = std::max(ys + 1, (size_t)(y1 * (double)height));
        size_t xs = (size_t)(x0 * (double)width);
        size_t xe = std::max(xs + 1, (size_t)(x1 * (double)width));
        size_t total = 0;
        size_t hits = 0;
        for (size_t y = ys; y < ye && y < height; y += 2){
            for (size_t x = xs; x < xe && x < width; x += 2){
                total++;
                hits += test(image.pixel(x, y)) ? 1 : 0;
            }
        }
        return total == 0 ? 0.0 : (double)hits / (double)total;
    };

    ZoomOverlayCheck ret;
    //  The bar: mostly black, one end fully black, a little white text. The
    //  strips are thinner than either bar (Switch 1's is about 6-8% high).
    auto check_strip = [&](double y0, double y1, const char* name, bool& bar){
        double dark = fraction(0.01, 0.99, y0, y1, zoom_dark);
        double white = fraction(0.01, 0.99, y0, y1, zoom_white);
        double end = std::max(
            fraction(0.01, 0.33, y0, y1, zoom_dark),
            fraction(0.67, 0.99, y0, y1, zoom_dark)
        );
        bar = dark >= 0.60 && end >= 0.70 && white >= 0.015 && white <= 0.30;
        ret.hint |= dark >= 0.60 && white >= 0.005;
        ret.detail += std::string(name) + " strip " + tostr_fixed(dark * 100, 0) + "% black, "
            + tostr_fixed(white * 100, 1) + "% white; ";
    };
    check_strip(0.005, 0.055, "top", ret.top_bar);
    check_strip(0.945, 0.995, "bottom", ret.bottom_bar);

    //  The border: a teal line across the top or bottom, and down a side.
    double row = 0;
    auto scan_rows = [&](double y0, double y1){
        size_t ye = std::min(height, (size_t)(y1 * (double)height));
        for (size_t y = (size_t)(y0 * (double)height); y < ye; y++){
            row = std::max(row, fraction(0.05, 0.95, (double)y / (double)height, (double)(y + 1) / (double)height, zoom_teal));
        }
    };
    scan_rows(0.0, 0.12);
    scan_rows(0.86, 1.0);
    double column = 0;
    auto scan_columns = [&](double x0, double x1){
        size_t xe = std::max((size_t)(x0 * (double)width) + 1, std::min(width, (size_t)(x1 * (double)width)));
        for (size_t x = (size_t)(x0 * (double)width); x < xe; x++){
            column = std::max(column, fraction((double)x / (double)width, (double)(x + 1) / (double)width, 0.15, 0.85, zoom_teal));
        }
    };
    scan_columns(0.0, 0.012);
    scan_columns(0.988, 1.0);
    ret.border = row >= 0.80 && column >= 0.80;
    ret.hint |= row >= 0.50 || column >= 0.50;
    ret.detail += "teal border " + tostr_fixed(row * 100, 0) + "% across, "
        + tostr_fixed(column * 100, 0) + "% down";
    return ret;
}

static constexpr size_t ZOOM_CHECK_FRAMES = 5;

StaticEncounterRng::ScreenZoom StaticEncounterRng::detect_zoom(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context
){
    size_t zoomed = 0;
    size_t unzoomed = 0;
    size_t frames = 0;
    std::string last_detail;
    std::string found;
    WallClock last_frame = WallClock::min();
    const WallClock start = current_time();
    while (frames < ZOOM_CHECK_FRAMES && seconds_since(start) < 5){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (!snapshot || snapshot.timestamp == last_frame){
            context.wait_until(current_time() + 50ms);
            continue;
        }
        last_frame = snapshot.timestamp;
        ZoomOverlayCheck check = detect_zoom_overlay(*snapshot.frame);
        frames++;
        last_detail = check.detail;
        if (check.top_bar || check.bottom_bar || check.border){
            zoomed++;
            found.clear();
            if (check.top_bar){
                found += "black bar with button hints at the top";
            }
            if (check.bottom_bar){
                found += std::string(found.empty() ? "" : ", ") + "black bar with button hints at the bottom";
            }
            if (check.border){
                found += std::string(found.empty() ? "" : ", ") + "teal border";
            }
        }else if (!check.hint){
            unzoomed++;
        }
        context.wait_until(current_time() + 200ms);
    }
    std::string counts = " (" + std::to_string(zoomed) + " of " + std::to_string(frames)
        + " frames zoomed, " + std::to_string(unzoomed) + " clearly not; last frame: " + last_detail + ")";
    if (frames > 0 && zoomed * 2 > frames){
        env.log("Zoom overlay found on screen: " + found + "." + counts, COLOR_BLUE);
        return ScreenZoom::ZOOMED;
    }
    if (frames > 0 && unzoomed * 2 > frames){
        env.log("No zoom overlay on screen." + counts, COLOR_BLUE);
        return ScreenZoom::UNZOOMED;
    }
    env.log("Zoom overlay unclear" + (frames == 0 ? std::string(" (no video)") : counts) + ".", COLOR_ORANGE);
    return ScreenZoom::UNKNOWN;
}


void StaticEncounterRng::run_rng(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();
    m_rng_overlay.reset();
    m_rng_overlay = std::make_unique<StaticRngOverlay>(m_system.overlay());
    StaticRngOverlay& ui = *m_rng_overlay;

    //  Read every setting up front so a bad one fails before any watching starts.
    //  Both seed boxes empty: find the seed here from the player's blinks, as the
    //  Blink Seed Finder does, instead of re-finding the advance after known seeds.
    const bool find_seed = seed_box_empty(SEED0) && seed_box_empty(SEED1);
    Xorshift128State known_state;
    if (!find_seed){
        if (seed_box_empty(SEED0) || seed_box_empty(SEED1)){
            throw UserSetupError(env.logger(),
                "Only one seed is filled in. Fill in both seeds, or leave both empty to find the "
                "seed here from the player's blinks."
            );
        }
        uint64_t seed0 = parse_seed(env.logger(), "Seed 0", SEED0);
        uint64_t seed1 = parse_seed(env.logger(), "Seed 1", SEED1);
        known_state = xorshift128_state_from_seed_pair(seed0, seed1);
        remember_seeds(seed0, seed1);
    }
    BdspStaticTemplate tmpl;
    tmpl.species = "Target";
    tmpl.level = LEVEL;
    tmpl.guaranteed_ivs = GUARANTEED_IVS;
    tmpl.ability_kind = (uint8_t)ABILITY_KIND.current_value();
    tmpl.gender_ratio = GENDER_RATIO;
    tmpl.shiny_locked = SHINY_LOCKED;
    //  Roamer generation comes only from the Mesprit and Cresselia presets.
    tmpl.roamer = false;
    int64_t preset_delay = 0;
    double hold_up_seconds = HOLD_UP_SECONDS;
    double mash_a_seconds = MASH_A_SECONDS;
    uint16_t sequence_start = SEQUENCE_START;
    bool timeline = TIMELINE_MODE;
    uint8_t leadin_a_presses = LEADIN_A_PRESSES;
    uint8_t timed_a_presses = TIMED_A_PRESSES;
    size_t preset = ENCOUNTER_PRESET.current_value();
    if (preset != PRESET_CUSTOM && preset <= std::size(ENCOUNTER_PRESETS)){
        const EncounterPreset& p = ENCOUNTER_PRESETS[preset - 1];
        tmpl.species = p.display;
        tmpl.level = p.level;
        tmpl.guaranteed_ivs = p.guaranteed_ivs;
        tmpl.ability_kind = p.ability_kind;
        tmpl.gender_ratio = p.gender_ratio;
        tmpl.shiny_locked = p.shiny_locked;
        tmpl.roamer = p.roamer;
        preset_delay = p.press_delay;
        hold_up_seconds = p.hold_up_seconds;
        mash_a_seconds = p.mash_a_seconds;
        sequence_start = p.sequence_start;
        timeline = p.timeline;
        timed_a_presses = p.timed_a_presses;
        if (p.leadin_a_presses >= 0){
            leadin_a_presses = (uint8_t)p.leadin_a_presses;
            env.log(std::string(p.display) + " uses " + std::to_string(leadin_a_presses)
                + " A press(es) before the timed A (overrides the setting).", COLOR_BLUE);
        }
        env.log(std::string("Using PokeFinder's data for ") + p.display + ": level "
            + std::to_string(p.level) + ", " + std::to_string(p.guaranteed_ivs)
            + " perfect IVs" + (p.shiny_locked ? ", shiny locked" : "")
            + (p.roamer ? ", roamer" : "") + ".", COLOR_BLUE);
    }

    //  Every other setting the run reads. The Arceus and Palkia presets fix them
    //  all to what their successful runs used (Arceus and
    //  Palkia): only Extra Encounter Offset, the eye (box, source, player
    //  model), the seeds and their search range, Dry Run and Sleep When Done
    //  stay with the user.
    bool fx_POKEMON_BLINKS = POKEMON_BLINKS;
    uint16_t fx_TID = TID;
    uint16_t fx_SID = SID;
    size_t fx_SYNCHRONIZE = SYNCHRONIZE.current_value();
    ShinyWanted fx_SHINY_WANTED = SHINY_WANTED;
    uint8_t fx_MIN_IV = MIN_IV;
    size_t fx_NATURE_WANTED = NATURE_WANTED.current_value();
    uint16_t fx_MAX_WAIT_MINUTES = MAX_WAIT_MINUTES;
    ShortcutDirection fx_TURN_DIRECTION = TURN_DIRECTION;
    uint16_t fx_PRESS_LATENCY_MS = PRESS_LATENCY_MS;
    double fx_MIN_PRESS_WINDOW = MIN_PRESS_WINDOW;
    uint16_t fx_CRY_WAIT_MS = CRY_WAIT_MS;
    bool fx_UNZOOM_BEFORE_TURN = UNZOOM_BEFORE_TURN;
    uint8_t fx_DIALOGUE_A_PRESSES = DIALOGUE_A_PRESSES;
    uint16_t fx_DIALOGUE_GAP_MS = DIALOGUE_GAP_MS;
    AntiFidget fx_ANTI_FIDGET = ANTI_FIDGET;
    uint16_t fx_FIDGET_EVERY_SECONDS = FIDGET_EVERY_SECONDS;
    uint16_t fx_FIDGET_GAP_MS = FIDGET_GAP_MS;
    DexSwitch fx_DEX_SWITCH = DEX_SWITCH;
    uint32_t fx_DEX_TARGET_MAX = DEX_TARGET_MAX;
    double fx_DEX_CLOSE_MINUTES = DEX_CLOSE_MINUTES;
    uint16_t fx_DEX_FIRST_SCROLLS = DEX_FIRST_SCROLLS;
    uint16_t fx_DEX_SCROLL_GAP_MS = DEX_SCROLL_GAP_MS;
    if (preset != PRESET_CUSTOM && preset <= std::size(ENCOUNTER_PRESETS)){
        const EncounterPreset& p = ENCOUNTER_PRESETS[preset - 1];
        std::string slug = p.slug;
        if (slug == "arceus" || slug == "palkia"){
            fx_POKEMON_BLINKS = false;
            fx_TID = 0;
            fx_SID = 0;
            fx_SYNCHRONIZE = NATURE_NONE;
            fx_SHINY_WANTED = ShinyWanted::SHINY;
            fx_MIN_IV = 0;
            fx_NATURE_WANTED = NATURE_NONE;
            fx_MAX_WAIT_MINUTES = 1440;
            fx_TURN_DIRECTION = ShortcutDirection::UP;
            fx_PRESS_LATENCY_MS = 50;
            fx_MIN_PRESS_WINDOW = 0.8;
            fx_CRY_WAIT_MS = 3000;
            fx_UNZOOM_BEFORE_TURN = true;
            fx_DIALOGUE_A_PRESSES = 2;
            fx_DIALOGUE_GAP_MS = 600;
            fx_ANTI_FIDGET = AntiFidget::OFF;
            fx_FIDGET_EVERY_SECONDS = 60;
            fx_FIDGET_GAP_MS = 600;
            fx_DEX_SWITCH = DexSwitch::R;
            fx_DEX_TARGET_MAX = 100000;
            fx_DEX_CLOSE_MINUTES = 4.0;
            fx_DEX_FIRST_SCROLLS = 10;
            fx_DEX_SCROLL_GAP_MS = 250;
            env.log(std::string(p.display) + ": using its fixed settings (shiny wanted, any IVs and "
                "nature, no Synchronize, The Pokemon Blinks Too off, turn Up, press latency 50 ms, "
                "minimum press window 0.8 s, unzoom and 2 A presses before turning, keep awake with ZL "
                "every 4 min, Pokedex fast advance with R, longest wait 1440 min"
                + std::string(p.timeline ? ", timeline: flute walk 5 s and 2 A, stop mashing 15 s before "
                    "the final A, 2 backup A presses 0.1 s apart, Measured blink model" : "")
                + "). Only Extra Encounter Offset, the eye and the seeds come from the settings.",
                COLOR_BLUE);
        }
    }

    uint16_t tsv = (uint16_t)(((uint16_t)fx_TID ^ (uint16_t)fx_SID) >> 4);
    uint8_t synchronize = fx_SYNCHRONIZE == NATURE_NONE
        ? BDSP_NO_SYNCHRONIZE
        : (uint8_t)fx_SYNCHRONIZE;

    int64_t total_offset = preset_delay + (int64_t)ENCOUNTER_OFFSET;
    env.log("The final A is pressed " + std::to_string(total_offset) + " advances before the target ("
        + std::to_string(preset_delay) + " for this encounter, plus "
        + std::to_string((int64_t)ENCOUNTER_OFFSET) + " from Extra Encounter Offset).", COLOR_BLUE);

    ShinyWanted shiny_wanted = fx_SHINY_WANTED;
    uint8_t min_iv = fx_MIN_IV;
    size_t nature_wanted = fx_NATURE_WANTED;
    if (tmpl.shiny_locked && shiny_wanted != ShinyWanted::ANY){
        throw UserSetupError(env.logger(),
            "This encounter is set as shiny locked, so a shiny target can never be found."
        );
    }

    double turn_seconds = 0;
    ShortcutDirection direction = fx_TURN_DIRECTION;
    if (direction != ShortcutDirection::NONE){
        turn_seconds = std::chrono::duration<double>(TURN_TAP + TURN_SETTLE).count();
    }
    LeadInPresses lead_in;
    lead_in.count = leadin_a_presses;
    lead_in.gap_seconds = (double)(uint16_t)fx_CRY_WAIT_MS / 1000.0;
    turn_seconds += lead_in.seconds();
    if (timed_a_presses > 1){
        const char* times[] = {"", "once", "twice", "3 times"};
        env.log(std::string("Pressing the timed A ") + times[std::min<uint8_t>(timed_a_presses, 3)] + ", "
            + tostr_fixed(std::chrono::duration<double>(TIMED_A_HOLD + TIMED_A_GAP).count(), 2)
            + " s apart. The first is the timed one.", COLOR_BLUE);
    }
    if (hold_up_seconds > 0){
        turn_seconds += hold_up_seconds;
        env.log("Holding Up for " + tostr_fixed(hold_up_seconds, 1) + " s"
            + (mash_a_seconds > 0 ? ", mashing A for the first " + tostr_fixed(std::min(mash_a_seconds, hold_up_seconds), 1) + " s" : std::string())
            + ", before the A presses.", COLOR_BLUE);
    }
    if (lead_in.active()){
        env.log("Pressing A " + std::to_string(lead_in.count) + " time(s) before the timed A, "
            + tostr_fixed(lead_in.gap_seconds, 1) + " s apart (" + tostr_fixed(lead_in.seconds(), 1)
            + " s in all).", COLOR_BLUE);
    }else{
        env.log("No A presses before the timed A: a single A starts the battle.", COLOR_BLUE);
    }
    //  Whether the Switch zoom is on, from its overlay on screen. It decides the
    //  zoom-off before turning and the zoom off/on around fast advance.
    ScreenZoom screen_zoom = detect_zoom(env, context);
    bool zoomed = fx_UNZOOM_BEFORE_TURN;
    switch (screen_zoom){
    case ScreenZoom::UNZOOMED:
        zoomed = false;
        env.log("Not zoomed in: skipping the zoom-off (double Home) before turning and the zoom "
            "off/on in fast advance.", COLOR_BLUE);
        break;
    case ScreenZoom::ZOOMED:
        zoomed = true;
        env.log("Zoomed in: the zoom goes off (double Home) before turning, and off/on around "
            "fast advance.", COLOR_BLUE);
        break;
    default:
        env.log(std::string("Zoom unclear: following Turn Off Zoom Before Turning (")
            + (zoomed ? "on" : "off") + ") for the turn and for fast advance.", COLOR_ORANGE);
        break;
    }
    //  Before any blinks are watched: make sure the "time and place" box is up.
    ui.status.set_text("Checking the \"time and place\" box");
    stop_fidgeting_at_start(env, context, zoomed, Milliseconds((uint16_t)fx_FIDGET_GAP_MS));
    if (AUTO_EYE && EYE_SOURCE == EyeSource::CAPTURE){
        find_eye_box(env, context, ui, screen_zoom);
    }
    PrepPresses prep;
    prep.unzoom = zoomed;
    prep.a_presses = fx_DIALOGUE_A_PRESSES;
    prep.a_gap = Milliseconds((uint16_t)fx_DIALOGUE_GAP_MS);
    turn_seconds += prep.seconds();
    if (!timeline && sequence_start > 0){
        //  Start the sequence a fixed number of advances before the target. The
        //  final A is still aimed as before; the turn just comes earlier.
        int64_t span = (int64_t)sequence_start - total_offset;
        double span_seconds = (double)span * MEASURED_TICK_SECONDS;
        if (span <= 0){
            env.log("Sequence start " + std::to_string(sequence_start) + " is not before the final A ("
                + std::to_string(total_offset) + " before the target), so it is ignored.", COLOR_ORANGE);
        }else if (span_seconds < turn_seconds){
            env.log("The sequence needs " + tostr_fixed(turn_seconds, 1) + " s, more than the "
                + std::to_string(span) + " advances (" + tostr_fixed(span_seconds, 1) + " s) from advance "
                + std::to_string(sequence_start) + " before the target to the final A, so it starts earlier.", COLOR_ORANGE);
        }else{
            env.log("The sequence starts " + std::to_string(sequence_start) + " advances before the target: "
                + std::to_string(span) + " advances (about " + tostr_fixed(span_seconds, 1) + " s) before the final A. "
                + tostr_fixed(span_seconds - turn_seconds, 1) + " s of it is waited out just before the final A.", COLOR_BLUE);
            turn_seconds = span_seconds;
        }
    }
    double flute_seconds = 0;
    if (timeline){
        if ((int64_t)sequence_start <= total_offset + (int64_t)TIMELINE_COUNTDOWN_TICKS + 1){
            throw UserSetupError(env.logger(),
                "Timeline mode needs Start the Sequence At (the timeline buffer, 227 for Arceus) well above "
                "the final A delay (" + std::to_string(total_offset) + ")."
            );
        }
        flute_seconds = timeline_flute_seconds(prep, TIMELINE_FLUTE_WALK_SECONDS, TIMELINE_FLUTE_A_PRESSES);
        //  Enough room for the flute walk and the whole timeline (counted as player
        //  ticks, which only overestimates it: the Pokemon's blinks make it shorter).
        turn_seconds = flute_seconds + FLUTE_MARGIN_SECONDS
            + (double)((int64_t)sequence_start - total_offset) * MEASURED_TICK_SECONDS;
        env.log("Timeline mode: the timeline starts " + std::to_string(sequence_start) + " advances before the target "
            "and the final A goes in at timeline count target - " + std::to_string(total_offset) + ". Before it: "
            "walk Up " + tostr_fixed(TIMELINE_FLUTE_WALK_SECONDS, 1) + " s to the flute prompt and press A "
            + std::to_string(TIMELINE_FLUTE_A_PRESSES) + " time(s).", COLOR_BLUE);
        {
            env.log("Timeline blink model: Measured (3 s player pause after the cutscene A, no RNG call "
                "for it, Arceus blinks every 3.7-13.9 s). It expects the encounter's own delay, so "
                "Extra Encounter Offset should be 0.", COLOR_BLUE);
            if ((int64_t)ENCOUNTER_OFFSET != 0){
                env.log("Extra Encounter Offset is " + std::to_string((int64_t)ENCOUNTER_OFFSET)
                    + ", but the Measured blink model expects 0. The final A is aimed "
                    + std::to_string(total_offset) + " before the target instead of "
                    + std::to_string(preset_delay) + ". Set it to 0 unless you mean to.", COLOR_ORANGE);
            }
        }
    }
    double latency_seconds = (double)fx_PRESS_LATENCY_MS / 1000.0;

    env.log("Eye Box is at X " + std::to_string((uint16_t)EYE_X) + ", Y " + std::to_string((uint16_t)EYE_Y)
        + ", " + std::to_string((uint16_t)EYE_WIDTH) + "x" + std::to_string((uint16_t)EYE_HEIGHT) + " px"
        + " (the red box on the video).");

    BlinkRecoveryConfig config;
    config.npcs = 1;
    config.keep_awake_interval = std::chrono::seconds(fx_FIDGET_EVERY_SECONDS);
    switch ((AntiFidget)fx_ANTI_FIDGET){
    case AntiFidget::PLUS_LEFT:{
        Milliseconds gap((uint16_t)fx_FIDGET_GAP_MS);
        config.nudge = [&env, gap](ProControllerContext& c){
            env.log("Stop fidgeting: + then Left.");
            pbf_press_button(c, BUTTON_PLUS, 80ms, gap);
            pbf_press_dpad(c, DPAD_LEFT, 80ms, 400ms);
        };
        break;
    }
    case AntiFidget::OFF:
        //  No presses at all while watching (no keep-awake either).
        config.nudge = [](ProControllerContext&){};
        break;
    default:
        break;
    }

    auto accept = [&](const BdspPokemonResult& result){
        switch (shiny_wanted){
        case ShinyWanted::SHINY:
            if (result.shiny == BdspShiny::None){
                return false;
            }
            break;
        case ShinyWanted::SQUARE:
            if (result.shiny != BdspShiny::Square){
                return false;
            }
            break;
        default:
            break;
        }
        for (size_t c = 0; c < 6; c++){
            if (result.ivs[c] < min_iv){
                return false;
            }
        }
        if (nature_wanted != NATURE_NONE && result.nature != nature_wanted){
            return false;
        }
        return true;
    };

    bool noisy = fx_POKEMON_BLINKS;
    if (noisy && timeline){
        throw UserSetupError(env.logger(),
            "Timeline mode is for re-finding in the cave from the player's blinks only. Turn off The "
            "Pokemon Blinks Too."
        );
    }
    if (noisy && find_seed){
        throw UserSetupError(env.logger(),
            "Finding the seed here needs the player's eye to be the only thing blinking. Fill in "
            "Seed 0 and Seed 1 (from the Blink Seed Finder), or turn off The Pokemon Blinks Too."
        );
    }

    //  Watch the player's eye in front of the Pokemon.
    std::vector<BdspEyeTemplate> setups = bedroom_eye_templates(PLAYER_MODEL.model_number());
    setups[0].box = eye_box();
    std::vector<ImageRGB32> eyes;
    if (EYE_SOURCE == EyeSource::CAPTURE){
        env.log("Capturing your eye from the screen. Face the camera and keep still.");
        eyes.emplace_back(capture_open_eye(env, context, setups[0].box));
    }else{
        eyes = load_eye_templates(setups);
    }

    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;
    make_blink_watchers(setups, eyes, watchers, callbacks);

    if (noisy){
        uint64_t range = SEARCH_MAX;
        if (range > NOISY_MAX_RANGE){
            env.log("Search range cut to " + std::to_string(NOISY_MAX_RANGE)
                + " advances, the most searched with a Pokemon blinking.", COLOR_ORANGE);
            range = NOISY_MAX_RANGE;
        }

        //  2. Find out where the RNG is, Pokemon blinks included.
        env.log("Re-finding the advance with the Pokemon's blinks taken into account. "
            "Face the camera and keep still. This needs about " + std::to_string(NOISY_MIN_BLINKS)
            + " player blinks.");
        ui.advance.set_refinding();
        ui.status.set_text("Watching blinks. Keep still.");
        WallClock origin;
        double threshold = 0;
        NoisyFit fit = reidentify_with_pokemon_blinks(
            env, context, watchers, callbacks, COLLECTION_DISPLAY, config,
            known_state, range, origin, threshold
        );
        if (!fit.success){
            throw UserSetupError(env.logger(),
                "Gave up: " + fit.failure_reason + ". Check the overlay box is on the "
                "player's eye, that the player faces the camera, and that the range covers "
                "the advances since the seeds were found."
            );
        }
        NoisySim sim = fit.sim;
        sim.run_until(seconds_since(origin));
        ui.advance.set_advance(sim, origin);
        ui.status.set_text("Found from blinks (Pokemon blinks too)");
        STATE_DISPLAY.set_state(known_state, sim.count);
        STATE_DISPLAY.set_confidence_unique();
        env.log("Currently at advance " + std::to_string(sim.count) + ".", COLOR_BLUE);

        //  3. Pick a target that gives what is wanted and can still be reached,
        //  4. wait for it, re-fitting on recent blinks, and only go ahead after a
        //     confident final check. If that never comes, or a re-fit leaves too
        //     little time, give the target up and pick the next one.
        int64_t offset = total_offset;
        //  The final checks start this long before the turn, a few seconds apart,
        //  so up to three re-fits on fresh blinks fit in while the eye is still
        //  in view (after the turn it is not).
        const double FINAL_CHECK_BEFORE = 50;
        const double FINAL_CHECK_GAP = 8;
        const int FINAL_CHECK_TRIES = 5;
        //  The last re-fit is done this long before the first press of the turn
        //  sequence (the dialogue A presses, the zoom-off, the turn), so only the
        //  sequence itself goes unwatched. It starts earlier by twice the slowest
        //  re-fit so far. If the turn is closer than LAST_FIT_FLOOR without it, the
        //  last clean final check is used.
        const double LAST_FIT_BEFORE = 1.0;
        const double LAST_FIT_FLOOR = 0.3;
        //  A final check is confident on any clean re-fit (enough blinks, a fit
        //  found) with a wide enough press window: the fit is exact at its last
        //  blink and every re-fit re-times the press, so earlier moves do not matter.
        //  The target is given up if a single re-fit within this long before the
        //  final A moves the forecast by RELOCK_JUMP or more: that is a re-lock
        //  onto a different fit, not noise.
        const Seconds JUMP_WINDOW = std::chrono::seconds(240);
        const int64_t RELOCK_JUMP = 5;
        const int TARGET_TRIES = 5;
        double lead_seconds = turn_seconds + latency_seconds + SAFETY_SECONDS + LAST_REFIT_LEAD + FINAL_CHECK_BEFORE;
        double max_seconds = (double)fx_MAX_WAIT_MINUTES * 60.0;
        BdspStaticSearcher searcher(known_state, tmpl, tsv, synchronize);

        //  When to press for "press_advance" under a forecast: between the advance
        //  before and the advance itself, the same aim the player-only path takes
        //  from middle_of_advance().
        auto press_window = [](const NoisySim& from, uint64_t press_advance, double& press, double& width){
            NoisySim ahead = from;
            double before = from.next_time(), at = from.next_time();
            bool player_tick;
            uint32_t roll;
            while (ahead.count < press_advance){
                double when = ahead.step(player_tick, roll);
                if (ahead.count == press_advance - 1){
                    before = when;
                }
                if (ahead.count == press_advance){
                    at = when;
                }
            }
            press = (before + at) / 2;
            width = at - before;
        };

        //  The first wanted target in [from, to] whose final A can still be made
        //  in time: at least "lead_seconds" away (the final checks and the turn),
        //  and at most "latest_seconds" away (< 0 for no limit). Fast advance and
        //  the target pick both use this, so they agree on what is too close.
        const double min_window = fx_MIN_PRESS_WINDOW;
        //  Targets skipped for a narrow press window stay skipped for the rest of
        //  the run: a later fit can make the same
        //  target look wide again, but the run should go for one that looked
        //  good, not come back to it.
        std::set<uint64_t> narrow_skipped;
        auto first_reachable = [&](uint64_t from, uint64_t to, double latest_seconds, BdspRngHit& out){
            NoisySim now_sim = sim;
            double now = seconds_since(origin);
            now_sim.run_until(now);
            while (from <= to){
                std::vector<BdspRngHit> hits = searcher.scan(from, to, accept, true, &context);
                if (hits.empty()){
                    return false;
                }
                const BdspRngHit& candidate = hits[0];
                from = candidate.advances + 1;
                int64_t press = (int64_t)candidate.advances - offset;
                if (press < 2 || (uint64_t)press - 1 <= now_sim.count){
                    continue;
                }
                if (narrow_skipped.count(candidate.advances) != 0){
                    continue;
                }
                double press_seconds = 0;
                double width = 0;
                press_window(sim, (uint64_t)press, press_seconds, width);
                double from_now = press_seconds - now;
                if (from_now < lead_seconds){
                    continue;
                }
                if (latest_seconds >= 0 && from_now > latest_seconds){
                    return false;
                }
                if (min_window > 0 && width < min_window){
                    narrow_skipped.insert(candidate.advances);
                    env.log("Skipping target " + std::to_string(candidate.advances) + " for this run: press window "
                        + tostr_fixed(width, 2) + "s < " + tostr_fixed(min_window, 2) + "s.", COLOR_ORANGE);
                    continue;
                }
                out = candidate;
                return true;
            }
            return false;
        };

        uint64_t given_up_through = 0;  //  targets at or before this were given up
        int fast_advance_reruns = 0;
        for (int target_try = 1; ; target_try++){
            if (target_try > TARGET_TRIES){
                throw UserSetupError(env.logger(),
                    "Gave up after " + std::to_string(TARGET_TRIES) + " targets: the final check "
                    "was never confident. Check the Eye Box, keep still, and run again."
                );
            }
            //  Fast advance in the Pokedex towards a far-off target: at the start,
            //  and again after a target was given up.
            bool fast_advance_chose_wait = false;   //  it stopped on purpose to wait
            {
                //  Stop once the natural wait to the final A is at most this; size
                //  the Down presses to land about AIM_SECONDS before the press.
                const double close_seconds = (double)fx_DEX_CLOSE_MINUTES * 60.0;
                //  The Up hold makes the turn start earlier, so aim that much
                //  farther out to keep the same room for the final checks. 3 minutes
                //  leaves room for about 4 regular re-fits and the final checks; the
                //  learned round model tends to give a little less than predicted,
                //  so rounds land about 3-4 minutes out.
                const double AIM_SECONDS = 180 + std::max(hold_up_seconds, 0.0);
                //  Size each round to cover this share of what is left (less than 1
                //  so it errs short, where the cost is only a longer wait). It was
                //  0.95, which on a 4000-advance round left 3-5 extra minutes.
                const double SIZE_SHARE = 0.99;
                //  Re-finding after the Pokedex takes about this long, and the
                //  advances keep passing meanwhile.
                const double REFIND_SECONDS = 180;
                const double gap_ms = (double)(uint16_t)fx_DEX_SCROLL_GAP_MS;
                //  What one round gives is a fixed part (opening and closing the menu
                //  and the Pokedex) plus a part per Down press, not a rate per press:
                //  in one run 1 press gave 319, 4 gave 410, 6 gave 485, 27 gave 1078
                //  and 77 gave 2577, about 300 + 30 a press. Both parts are learned
                //  from the rounds so far, leaning towards giving more, since
                //  overshooting loses the target.
                const double PRIOR_ROUND = 320;
                const double PRIOR_PER_PRESS = 45;
                std::vector<std::pair<double, double>> rounds_seen;    //  (presses, gained from the Pokedex)
                double round_cost = PRIOR_ROUND;
                double per_press = PRIOR_PER_PRESS;
                auto learn = [&](){
                    size_t n = rounds_seen.size();
                    double sx = 0, sy = 0, sxx = 0, sxy = 0;
                    for (const auto& r : rounds_seen){
                        sx += r.first;
                        sy += r.second;
                        sxx += r.first * r.first;
                        sxy += r.first * r.second;
                    }
                    double denom = (double)n * sxx - sx * sx;
                    double slope = 0;
                    if (n >= 2 && denom > 1e-9){
                        slope = ((double)n * sxy - sx * sy) / denom;
                    }else{
                        //  One round (or all with the same presses): take it all as per
                        //  press, which over-predicts together with the prior fixed part.
                        slope = sy / sx;
                    }
                    per_press = std::max(slope, 5.0);
                    //  The fixed part: the most any round gave beyond its presses, and
                    //  never under the prior, since a 1-press round has given 319.
                    double fixed = PRIOR_ROUND;
                    for (const auto& r : rounds_seen){
                        fixed = std::max(fixed, r.second - per_press * r.first);
                    }
                    round_cost = fixed;
                };
                uint64_t scrolls = (uint16_t)fx_DEX_FIRST_SCROLLS;
                for (int round = 1; round <= 30; round++){
                    NoisySim now_sim = sim;
                    now_sim.run_until(seconds_since(origin));
                    uint64_t now_count = now_sim.count;
                    //  The nearest target that can still be reached, by the same rule
                    //  the target pick uses, so one that is too close is skipped here
                    //  too instead of stopping the fast advance.
                    int64_t near_from = (int64_t)now_count + total_offset + 2;
                    uint64_t from = near_from < 0 ? 0 : (uint64_t)near_from;
                    from = std::max(from, given_up_through + 1);
                    BdspRngHit far_hit;
                    if (!first_reachable(from, now_count + (uint32_t)fx_DEX_TARGET_MAX, -1, far_hit)){
                        env.log("Fast advance: nothing wanted within "
                            + std::to_string((uint32_t)fx_DEX_TARGET_MAX) + " advances, so no fast advance.",
                            COLOR_ORANGE);
                        break;
                    }
                    int64_t press = (int64_t)far_hit.advances - total_offset;
                    //  The natural wait to the final A, and the natural rate, from
                    //  the forecast.
                    double press_at_seconds = 0;
                    double press_width = 0;
                    press_window(sim, (uint64_t)press, press_at_seconds, press_width);
                    double wait_seconds = press_at_seconds - seconds_since(origin);
                    double ahead = (double)(press - (int64_t)now_count);
                    double natural_rate = wait_seconds > 0 ? ahead / wait_seconds : 1.0;
                    //  Leave what passes while re-finding plus the aim, and cover the rest.
                    int64_t to_go = press - (int64_t)now_count
                        - (int64_t)(natural_rate * (REFIND_SECONDS + AIM_SECONDS));
                    env.log("Fast advance round " + std::to_string(round) + ": at advance "
                        + std::to_string(now_count) + ", target " + std::to_string(far_hit.advances)
                        + " (" + far_hit.result.to_string() + "), natural wait "
                        + tostr_fixed(wait_seconds / 60.0, 1) + " min, " + std::to_string(to_go)
                        + " advances to cover.", COLOR_BLUE);
                    ui.target.set_text("Target " + std::to_string(far_hit.advances)
                        + " (fast advance, final A at " + std::to_string(press) + ")", COLOR_GREEN);
                    ui.details.set_text(short_result(far_hit.result));
                    if (wait_seconds <= close_seconds){
                        env.log("Fast advance: close enough (" + tostr_fixed(wait_seconds / 60.0, 1)
                            + " min to the final A, within " + tostr_fixed(close_seconds / 60.0, 1)
                            + "), waiting out the rest.", COLOR_BLUE);
                        fast_advance_chose_wait = true;
                        break;
                    }
                    if (to_go < 1){
                        env.log("Fast advance: re-finding would take up the rest, waiting it out.", COLOR_BLUE);
                        fast_advance_chose_wait = true;
                        break;
                    }
                    //  A round gives at least its fixed part plus one press. If that
                    //  could overshoot, wait instead, even past the minutes setting.
                    double usable = (double)to_go - round_cost;
                    if (usable < per_press){
                        env.log("Fast advance: too close for another Down press (" + std::to_string(to_go)
                            + " to cover, a round gives about " + std::to_string((int64_t)round_cost) + " + "
                            + std::to_string((int64_t)per_press) + " a press); waiting "
                            + tostr_fixed(wait_seconds / 60.0, 1) + " min.", COLOR_BLUE);
                        fast_advance_chose_wait = true;
                        break;
                    }
                    uint64_t sized = (uint64_t)(usable * SIZE_SHARE / per_press);
                    scrolls = rounds_seen.empty() ? std::min(scrolls, sized) : sized;
                    if (scrolls < 1){
                        env.log("Fast advance: less than one Down press left, waiting out the rest.", COLOR_BLUE);
                        fast_advance_chose_wait = true;
                        break;
                    }
                    if (DRY_RUN){
                        env.log("Dry run: would press Down " + std::to_string(scrolls) + " times in the Pokedex.",
                            COLOR_BLUE);
                        break;
                    }

                    dex_fast_advance_round(
                        env, context, scrolls, Milliseconds((int64_t)gap_ms), (DexSwitch)fx_DEX_SWITCH,
                        Milliseconds((uint16_t)fx_FIDGET_GAP_MS), zoomed
                    );
                    env.log("Fast advance: pressed Down " + std::to_string(scrolls)
                        + " times. Re-finding the advance. Face the camera and keep still.");
                    ui.advance.set_refinding();
                    ui.status.set_text("Round " + std::to_string(round) + ": re-finding. Keep still.");

                    //  Blinks from before or during the menu are useless now.
                    watchers[0]->discard_before(current_time());
                    WallClock refit_start = current_time();
                    double expect = round_cost + per_press * (double)scrolls;
                    uint64_t low = now_count;
                    uint64_t high = rounds_seen.empty()
                        ? now_count + 15000
                        : now_count + (uint64_t)(expect * 2.0) + 3000;
                    WallClock new_origin;
                    double new_threshold = 0;
                    NoisyFit dex_fit = reidentify_with_pokemon_blinks(
                        env, context, watchers, callbacks, COLLECTION_DISPLAY, config,
                        known_state, high, new_origin, new_threshold, low
                    );
                    if (!dex_fit.success){
                        throw UserSetupError(env.logger(),
                            "Fast advance: the advance was not re-found after the Pokedex ("
                            + dex_fit.failure_reason + "). Run again with fewer Down presses in "
                            "the first round."
                        );
                    }
                    sim = dex_fit.sim;
                    origin = new_origin;
                    threshold = new_threshold;
                    ui.advance.set_advance(sim, origin);
                    ui.status.set_text("Fast advance round " + std::to_string(round) + " done");
                    NoisySim after = sim;
                    after.run_until(seconds_since(origin));
                    uint64_t gained = after.count > now_count ? after.count - now_count : 0;
                    //  Standing still while the advance is re-found also advances it, about
                    //  once a tick. Leave that out so only the Down presses are counted.
                    double natural = seconds_since(refit_start) / sim.tick;
                    double from_dex = std::max((double)gained - natural, 0.0);
                    rounds_seen.emplace_back((double)scrolls, from_dex);
                    learn();
                    env.log("Fast advance: now at advance " + std::to_string(after.count) + ", "
                        + std::to_string(gained) + " gained (about " + std::to_string((uint64_t)natural)
                        + " of them while re-finding), " + std::to_string((uint64_t)from_dex)
                        + " from " + std::to_string(scrolls) + " Down press(es). A round now looks like about "
                        + std::to_string((int64_t)round_cost) + " + " + tostr_fixed(per_press, 1)
                        + " a press.", COLOR_BLUE);
                    STATE_DISPLAY.set_state(known_state, after.count);
                    if (from_dex < 1){
                        throw UserSetupError(env.logger(),
                            "Fast advance: the Pokedex does not seem to advance the RNG. Turn Fast "
                            "Advance off."
                        );
                    }
                }
            }

            NoisySim now_sim = sim;
            now_sim.run_until(seconds_since(origin));
            int64_t first = (int64_t)now_sim.count + 2 + offset;
            uint64_t search_from = first < 0 ? 0 : (uint64_t)first;
            search_from = std::max(search_from, given_up_through + 1);
            //  Advances run a little faster than one a tick with the Pokemon blinking.
            uint64_t search_to = now_sim.count + (uint64_t)(max_seconds / sim.tick * 1.5) + 100
                + (offset > 0 ? (uint64_t)offset : 0);

            //  The first candidate that can still be reached in time.
            BdspRngHit hit;
            bool have_target = first_reachable(search_from, search_to, max_seconds, hit);
            if (!have_target){
                TARGET_DISPLAY.set_note("Nothing matches within the wait limit.");
                throw UserSetupError(env.logger(),
                    "Nothing within " + std::to_string((int)fx_MAX_WAIT_MINUTES) + " minutes gives "
                    "what you asked for. Loosen the filters or allow a longer wait."
                );
            }
            uint64_t press_advance = (uint64_t)((int64_t)hit.advances - offset);
            double press_seconds = 0;
            double window_seconds = 0;
            press_window(sim, press_advance, press_seconds, window_seconds);

            //  Fast advance stops only once the target it heads for is close, and
            //  it picks by the same rule, so this should not happen. If the target
            //  is still farther than fast advance would wait out (it stopped for
            //  another reason), go back to it rather than wait it out naturally.
            if (!DRY_RUN && !fast_advance_chose_wait && fast_advance_reruns < 2){
                double wait_seconds = press_seconds - seconds_since(origin);
                double close_seconds = (double)fx_DEX_CLOSE_MINUTES * 60.0;
                //  A little slack, so a target right at the limit is not sent back,
                //  and never for less than one fast-advance round can gain (the
                //  re-find alone takes about 3 minutes plus the 3-minute aim).
                if (wait_seconds > std::max(close_seconds, 360.0) + 30){
                    fast_advance_reruns++;
                    env.log("Target " + std::to_string(hit.advances) + " is "
                        + tostr_fixed(wait_seconds / 60.0, 1) + " min off, more than fast advance waits out ("
                        + tostr_fixed(close_seconds / 60.0, 1) + "). Fast-advancing again.", COLOR_ORANGE);
                    target_try--;
                    continue;
                }
            }

            TARGET_DISPLAY.set_target(hit.result, hit.advances);
            if (offset != 0){
                TARGET_DISPLAY.set_correction(offset);
            }
            env.log("Target advance " + std::to_string(hit.advances) + ": " + hit.result.to_string(), COLOR_BLUE);
            env.log("Pressing A at advance " + std::to_string(press_advance) + ", in about "
                + tostr_fixed((press_seconds - seconds_since(origin)) / 60.0, 1) + " minutes. "
                "The press window is " + tostr_fixed(window_seconds, 2) + "s wide.", COLOR_BLUE);
            ui.target.set_text("Target " + std::to_string(hit.advances)
                + " (final A at " + std::to_string(press_advance) + ")", COLOR_GREEN);
            ui.details.set_text(short_result(hit.result));
            ui.countdown.set_countdown(at_seconds(origin, press_seconds - latency_seconds));
            ui.phase.set_text("Waiting, re-checking blinks");
            if (window_seconds < NOISY_TIGHT_WINDOW){
                env.log("That window is tight because a Pokemon blink falls right next to a "
                    "player tick. Expect to miss by one now and then.", COLOR_ORANGE);
            }

            //  A Pokemon blink forecast on the wrong side of a player tick swaps
            //  which roll each gets, and everything after it goes wrong, so the
            //  forecast is refreshed rather than trusted for minutes on end.
            //  Re-fits are scheduled on the wall clock, not in seconds from
            //  "origin": every re-fit moves "origin" forward (to the oldest blink
            //  kept), which used to push each re-fit later by the previous gap
            //  (30 s, 60, 90, ... apart over a long wait).
            const Seconds REFIT_EVERY = std::chrono::seconds(30);
            WallClock next_refit = current_time() + REFIT_EVERY;
            std::string give_up_reason;
            RefitAnchor anchor_for_press;
            {
                CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
                InferenceSession session(subcontext, env.console, callbacks);
                WallClock next_nudge = current_time() + config.keep_awake_interval;
                int final_tries = 0;
                WallClock next_final = WallClock::min();
                bool confident = false;
                //  Where the last re-fit put its last tick, for the fit check in the log.
                RefitAnchor anchor;
                //  The slowest re-fit so far, so the last one is started early enough
                //  to be done LAST_FIT_BEFORE ahead of the turn sequence.
                double slowest_fit = 0.25;
                bool last_done = false;
                //  The forecast of the latest confident final check (both fits agreed),
                //  to fall back on if the last re-fit before the turn is not clean.
                bool have_agreed = false;
                NoisySim agreed_sim = sim;
                WallClock agreed_origin = origin;
                double agreed_press = press_seconds;
                double agreed_window = window_seconds;
                auto use_agreed = [&](){
                    sim = agreed_sim;
                    origin = agreed_origin;
                    press_seconds = agreed_press;
                    window_seconds = agreed_window;
                    ui.advance.set_advance(sim, origin);
                    ui.countdown.set_countdown(at_seconds(origin, press_seconds - latency_seconds));
                };
                while (true){
                    double now = seconds_since(origin);
                    double turn_seconds_from_now = press_seconds - latency_seconds - turn_seconds - now;
                    double last_fit_start = LAST_FIT_BEFORE + std::min(slowest_fit * 2, 2.0);
                    if (turn_seconds_from_now <= LAST_FIT_FLOOR){
                        //  The last re-fit's turn came and went (only if one ran very
                        //  slowly): an earlier clean final check is used, if any.
                        if (!confident || !have_agreed){
                            give_up_reason = "no final check where the 30- and 20-blink fits agreed before the turn";
                        }else{
                            use_agreed();
                            env.log("No time left for the last re-fit: pressing on the last final check "
                                "where both fits agreed.", COLOR_ORANGE);
                        }
                        break;
                    }
                    bool in_final = turn_seconds_from_now <= FINAL_CHECK_BEFORE;
                    WallClock wall_now = current_time();
                    bool do_last = !last_done && turn_seconds_from_now <= last_fit_start;
                    bool do_final = !do_last && in_final && !confident && final_tries < FINAL_CHECK_TRIES && wall_now >= next_final;
                    bool do_regular = !do_last && !in_final && wall_now >= next_refit;
                    if (do_final || do_regular || do_last){
                        next_refit = wall_now + REFIT_EVERY;
                        WallClock keep_from = current_time() - std::chrono::seconds(300);
                        watchers[0]->discard_before(keep_from);
                        NoisySim current = sim;
                        current.run_until(now);
                        uint64_t low = current.count > REFIT_MARGIN * 2 ? current.count - REFIT_MARGIN * 2 : 0;
                        uint64_t high = current.count + REFIT_MARGIN;
                        int64_t moved = 0;
                        bool estimated = false;
                        bool fits_agree = false;
                        WallClock fit_started = current_time();
                        bool refit = refit_recent(
                            env, context, watchers, known_state, threshold, low, high, sim, origin,
                            moved, estimated, anchor, fits_agree
                        );
                        double fit_took = std::chrono::duration<double>(current_time() - fit_started).count();
                        slowest_fit = std::max(slowest_fit, fit_took);
                        if (refit){
                            sim.run_until(seconds_since(origin));
                            press_window(sim, press_advance, press_seconds, window_seconds);
                            ui.advance.set_advance(sim, origin);
                            ui.countdown.set_countdown(at_seconds(origin, press_seconds - latency_seconds));
                        }
                        if (refit){
                            //  A single big move close to the final A is a re-lock.
                            WallClock press_wall = at_seconds(origin, press_seconds - latency_seconds);
                            WallClock window_start = press_wall - std::chrono::duration_cast<WallDuration>(JUMP_WINDOW);
                            if ((moved >= RELOCK_JUMP || moved <= -RELOCK_JUMP) && current_time() >= window_start){
                                double to_press = std::chrono::duration<double>(press_wall - current_time()).count();
                                give_up_reason = "a re-fit moved the forecast by " + std::to_string(moved)
                                    + " (" + std::to_string(RELOCK_JUMP) + " or more within "
                                    + std::to_string(JUMP_WINDOW.count() / 60) + " minutes of the final A, now "
                                    + tostr_fixed(to_press / 60.0, 1) + " min away), a re-lock onto a different "
                                    "fit, so this target would likely be missed";
                                break;
                            }
                        }
                        if (do_last){
                            //  The last look before the turn sequence: blinks up to about
                            //  LAST_FIT_BEFORE ahead of its first press. The press is
                            //  re-timed from this fit; only the sequence itself is unwatched.
                            last_done = true;
                            bool clean = refit && fits_agree;
                            bool narrow = clean && min_window > 0 && window_seconds < min_window;
                            WallClock turn_wall = at_seconds(origin, press_seconds - latency_seconds - turn_seconds);
                            double turn_in = std::chrono::duration<double>(turn_wall - current_time()).count();
                            env.log("Last re-fit before the turn (took " + tostr_fixed(fit_took * 1000, 0)
                                + " ms, the turn sequence starts in " + tostr_fixed(turn_in, 2) + " s): "
                                + (clean
                                    ? "both fits agree, forecast moved by " + std::to_string(moved)
                                        + (estimated ? " (Pokemon blink timing estimated)" : "")
                                        + ", press window " + tostr_fixed(window_seconds, 2) + "s."
                                    : refit
                                        ? std::string("the 30- and 20-blink fits disagree.")
                                        : std::string("no clean fit.")),
                                clean && !narrow ? COLOR_BLUE : COLOR_ORANGE);
                            if (clean && narrow){
                                give_up_reason = "the press window from the last re-fit is too narrow ("
                                    + tostr_fixed(window_seconds, 2) + "s)";
                                break;
                            }
                            if (!clean && !have_agreed){
                                give_up_reason = "the last re-fit before the turn was not clean (the 30- and "
                                    "20-blink fits did not agree), and no final check had them agree";
                                break;
                            }
                            if (!clean){
                                use_agreed();
                                env.log("Pressing on the last final check where both fits agreed instead.", COLOR_ORANGE);
                                turn_wall = at_seconds(origin, press_seconds - latency_seconds - turn_seconds);
                                turn_in = std::chrono::duration<double>(turn_wall - current_time()).count();
                            }
                            if (turn_in < 0.05){
                                give_up_reason = "the last re-fit moved the start of the turn sequence into the past ("
                                    + tostr_fixed(turn_in, 2) + " s)";
                                break;
                            }
                            confident = true;
                            ui.phase.set_text("Last re-fit done, turning");
                            break;
                        }
                        if (do_final){
                            final_tries++;
                            next_final = current_time() + std::chrono::duration_cast<WallDuration>(
                                std::chrono::duration<double>(FINAL_CHECK_GAP)
                            );
                            //  The window from the latest forecast.
                            bool narrow = min_window > 0 && window_seconds < min_window;
                            //  A clean re-fit (enough blinks, a fit found) gives the exact
                            //  position at its last blink; the press is aimed from it.
                            confident = refit && fits_agree && !narrow;
                            if (confident){
                                have_agreed = true;
                                agreed_sim = sim;
                                agreed_origin = origin;
                                agreed_press = press_seconds;
                                agreed_window = window_seconds;
                            }
                            NoisySim fit_now = sim;
                            fit_now.run_until(seconds_since(origin));
                            std::string why;
                            if (!refit){
                                why = " (no clean re-fit)";
                            }else if (!fits_agree){
                                why = " (the 30- and 20-blink fits disagree)";
                            }else if (narrow){
                                why = " (press window too narrow: " + tostr_fixed(window_seconds, 2)
                                    + "s < " + tostr_fixed(min_window, 2) + "s)";
                            }
                            env.log("Final check " + std::to_string(final_tries) + "/"
                                + std::to_string(FINAL_CHECK_TRIES) + ": fit at " + std::to_string(fit_now.count)
                                + ", forecast for target " + std::to_string(hit.advances) + " moved by "
                                + (refit ? std::to_string(moved) : std::string("?"))
                                + (estimated ? " (Pokemon blink timing estimated)" : "") + ", "
                                + (confident
                                    ? "confident (both fits agree, pressing on this re-fit)."
                                    : "not confident" + why + "."),
                                confident ? COLOR_BLUE : COLOR_ORANGE);
                            ui.phase.set_text(confident
                                ? "Final check confident"
                                : "Final check " + std::to_string(final_tries) + " not confident"
                            );
                            if (refit && fits_agree && narrow){
                                give_up_reason = "the press window is too narrow ("
                                    + tostr_fixed(window_seconds, 2) + "s)";
                                break;
                            }
                            if (!confident && final_tries >= FINAL_CHECK_TRIES){
                                env.log("No final check where both fits agreed yet: waiting for the last "
                                    "re-fit just before the turn.", COLOR_ORANGE);
                            }
                        }
                        if (refit){
                            double left = press_seconds - seconds_since(origin);
                            if (left < turn_seconds + latency_seconds + 1){
                                give_up_reason = "the re-fit moved the press too close to make it in time";
                                break;
                            }
                        }
                    }
                    subcontext.wait_until(std::min(
                        current_time() + std::chrono::seconds(1),
                        at_seconds(origin, press_seconds - latency_seconds - turn_seconds - last_fit_start)
                    ));
                    //  Not in the last stretch: a nudge could still be in flight at the turn.
                    if (turn_seconds_from_now > 8){
                        keep_awake_if_due(context, next_nudge, config.keep_awake_interval, config.nudge);
                    }
                    NoisySim shown = sim;
                    shown.run_until(seconds_since(origin));
                    STATE_DISPLAY.set_advances(shown.count);
                }
                anchor_for_press = anchor;
            }
            if (!give_up_reason.empty()){
                env.log("Not pressing for target " + std::to_string(hit.advances) + ": "
                    + give_up_reason + ". Picking the next target.", COLOR_ORANGE);
                ui.phase.set_text("Gave this target up, picking the next");
                given_up_through = hit.advances;
                continue;
            }

            if (window_seconds < NOISY_TIGHT_WINDOW){
                env.log("The final press window is only " + tostr_fixed(window_seconds, 2)
                    + "s wide. Expect to miss by one now and then.", COLOR_ORANGE);
            }
            WallClock press_at = at_seconds(origin, press_seconds - latency_seconds);
            WallClock turn_at = at_seconds(origin, press_seconds - latency_seconds - turn_seconds);
            if (anchor_for_press.valid){
                env.log("Last blink used: " + tostr_fixed(std::chrono::duration<double>(press_at - anchor_for_press.when).count(), 1)
                    + " s before the final A (" + tostr_fixed(std::chrono::duration<double>(turn_at - anchor_for_press.when).count(), 1)
                    + " s before the turn sequence, which takes " + tostr_fixed(turn_seconds, 1)
                    + " s). That stretch is forecast, not watched.", COLOR_BLUE);
            }

            turn_and_press(env, context, turn_at, press_at, direction, DRY_RUN, lead_in, prep, hold_up_seconds, mash_a_seconds, timed_a_presses, ui);
            ui.advance.set_text("Final A aimed at advance " + std::to_string(press_advance), COLOR_GREEN);
            ui.status.set_text("Finish the dialogue and catch it");
            remember_aim(hit.advances, press_advance);
            env.log("Aimed at advance " + std::to_string(press_advance) + " for target "
                + std::to_string(hit.advances) + ". Take it from here: finish the dialogue and "
                "catch it. If the spread is off, find it in PokeFinder and add the difference "
                "to Encounter Offset.", COLOR_BLUE);
            return;
        }
    }


    //  2. Find out where the RNG is: from scratch when no seeds were given (as
    //  the Blink Seed Finder does), otherwise re-found after the known seeds.
    BlinkRecovery recovery;
    if (find_seed){
        env.log("No seeds given: finding the seed here from the player's blinks, as the Blink "
            "Seed Finder does. Keep still. For the first 3 minutes the program learns what a "
            "blink looks like; about 50 blinks are needed in all (about 6 minutes).");
        ui.advance.set_text("Advance: finding the seed", COLOR_CYAN);
        ui.status.set_text("Finding the seed from blinks. Keep still.");
        recovery = recover_state_from_blinks(
            env, context, watchers, callbacks, COLLECTION_DISPLAY, config
        );
    }else{
        env.log("Re-finding the advance after the known seeds from the player's blinks.");
        ui.advance.set_refinding();
        ui.status.set_text("Watching blinks. Keep still.");
        recovery = reidentify_from_known_state(
            env, context, watchers, callbacks, COLLECTION_DISPLAY, config,
            known_state, (uint64_t)SEARCH_MAX
        );
    }
    if (!recovery.success){
        throw UserSetupError(env.logger(),
            "Gave up: " + recovery.failure_reason + ". Check the overlay box is on the "
            "player's eye, that the character model matches, that the player faces the "
            "camera, and that no other character on the map blinks."
        );
    }
    if (find_seed){
        //  Everything after this (fast advance re-finds included) counts from the found state.
        known_state = recovery.state;
        env.log("Seed found here, confirmed over " + std::to_string(recovery.events)
            + " rolls. Put the seeds below under Seed 0 and Seed 1 to re-find faster next time.",
            COLOR_BLUE);
        ui.status.set_text("Seed found from the player's blinks", COLOR_GREEN);
        uint64_t found0 = 0;
        uint64_t found1 = 0;
        xorshift128_state_to_seed_pair(known_state, found0, found1);
        remember_seeds(found0, found1);
    }
    {
        uint64_t seed0 = 0;
        uint64_t seed1 = 0;
        xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
        env.log("State: " + recovery.state.to_string(), COLOR_BLUE);
        env.log("PokeFinder seeds: " + tostr_hex_padded(16, seed0)
            + " " + tostr_hex_padded(16, seed1), COLOR_BLUE);
    }
    uint64_t now_advance = recovery.clock.advance_at(current_time());
    ui.advance.set_advance(recovery.clock);
    ui.status.set_text("Found from the player's blinks");
    STATE_DISPLAY.set_state(recovery.state, now_advance);
    STATE_DISPLAY.set_confidence_unique();
    env.log("Currently at advance " + std::to_string(now_advance)
        + ", tick " + tostr_fixed(recovery.clock.tick_seconds, 4) + "s.", COLOR_BLUE);

    //  2b. Fast advance in the Pokedex towards a far-off target, for encounters
    //  that do not blink. Same rounds and round model as with the Pokemon
    //  blinking; each re-find is player-only, keeps the blink threshold already
    //  learned (so it needs only the minimum blinks, not 3 minutes of learning)
    //  and searches a window around where the round should have landed.
    {
        const double close_seconds = (double)fx_DEX_CLOSE_MINUTES * 60.0;
        //  The Up hold makes the turn start earlier, so aim that much farther out.
        const double AIM_SECONDS = 150 + std::max(hold_up_seconds, 0.0);
        //  A re-find with the threshold kept needs about 8 blinks (1.5 minutes);
        //  leave room for a slow one.
        const double REFIND_SECONDS = 150;
        //  How long to look inside the narrow window before searching wider.
        const Seconds NARROW_TIMEOUT = std::chrono::seconds(360);
        //  With the blink already learned, 7 fresh blinks pin the advance down as in
        //  Project_Xs; more are collected while they fit more than one position.
        const size_t FAST_ADVANCE_REFIND_BLINKS = 7;
        const Milliseconds scroll_gap((uint16_t)fx_DEX_SCROLL_GAP_MS);
        const double fa_lead = turn_seconds + latency_seconds + SAFETY_SECONDS
            + std::chrono::duration<double>(config.reanchor_interval).count();
        BdspStaticSearcher fa_searcher(recovery.state, tmpl, tsv, synchronize);
        DexRoundModel model;
        uint64_t scrolls = (uint16_t)fx_DEX_FIRST_SCROLLS;
        for (int round = 1; round <= 30; round++){
            double spa = recovery.clock.tick_seconds / (double)recovery.clock.npcs;
            double natural_rate = 1.0 / spa;
            uint64_t now_count = recovery.clock.advance_at(current_time());
            //  The nearest target far enough off to be reached, by the same rule
            //  as the target pick below.
            int64_t near_from = (int64_t)now_count + (int64_t)std::ceil(fa_lead / spa) + 2 + total_offset;
            uint64_t from = near_from < 0 ? 0 : (uint64_t)near_from;
            std::vector<BdspRngHit> far_hits = fa_searcher.scan(
                from, now_count + (uint32_t)fx_DEX_TARGET_MAX, accept, true, &context
            );
            if (far_hits.empty()){
                env.log("Fast advance: nothing wanted within "
                    + std::to_string((uint32_t)fx_DEX_TARGET_MAX) + " advances, so no fast advance.",
                    COLOR_ORANGE);
                break;
            }
            const BdspRngHit far_hit = far_hits[0];
            int64_t press = (int64_t)far_hit.advances - total_offset;
            double wait_seconds = std::chrono::duration<double>(
                recovery.clock.middle_of_advance((uint64_t)press) - current_time()
            ).count();
            //  Leave what passes while re-finding plus the aim, and cover the rest.
            int64_t to_go = press - (int64_t)now_count
                - (int64_t)(natural_rate * (REFIND_SECONDS + AIM_SECONDS));
            env.log("Fast advance round " + std::to_string(round) + ": at advance "
                + std::to_string(now_count) + ", target " + std::to_string(far_hit.advances)
                + " (" + far_hit.result.to_string() + "), natural wait "
                + tostr_fixed(wait_seconds / 60.0, 1) + " min, " + std::to_string(to_go)
                + " advances to cover.", COLOR_BLUE);
            ui.target.set_text("Target " + std::to_string(far_hit.advances)
                + " (fast advance, final A at " + std::to_string(press) + ")", COLOR_GREEN);
            ui.details.set_text(short_result(far_hit.result));
            if (wait_seconds <= close_seconds){
                env.log("Fast advance: close enough (" + tostr_fixed(wait_seconds / 60.0, 1)
                    + " min to the final A, within " + tostr_fixed(close_seconds / 60.0, 1)
                    + "), waiting out the rest.", COLOR_BLUE);
                break;
            }
            if (to_go < 1){
                env.log("Fast advance: re-finding would take up the rest, waiting it out.", COLOR_BLUE);
                break;
            }
            //  A round gives at least its fixed part plus one press. If that
            //  could overshoot, wait instead, even past the minutes setting.
            double usable = (double)to_go - model.round_cost;
            if (usable < model.per_press){
                env.log("Fast advance: too close for another Down press (" + std::to_string(to_go)
                    + " to cover, a round gives about " + std::to_string((int64_t)model.round_cost) + " + "
                    + std::to_string((int64_t)model.per_press) + " a press); waiting "
                    + tostr_fixed(wait_seconds / 60.0, 1) + " min.", COLOR_BLUE);
                break;
            }
            uint64_t sized = (uint64_t)(usable * 0.95 / model.per_press);
            scrolls = model.rounds_seen.empty() ? std::min(scrolls, sized) : sized;
            if (scrolls < 1){
                env.log("Fast advance: less than one Down press left, waiting out the rest.", COLOR_BLUE);
                break;
            }
            if (DRY_RUN){
                env.log("Dry run: would press Down " + std::to_string(scrolls) + " times in the Pokedex.",
                    COLOR_BLUE);
                break;
            }

            ui.phase.set_text("Fast advance round " + std::to_string(round) + ": Pokedex");
            dex_fast_advance_round(
                env, context, scrolls, scroll_gap, (DexSwitch)fx_DEX_SWITCH,
                Milliseconds((uint16_t)fx_FIDGET_GAP_MS), zoomed
            );
            env.log("Fast advance: pressed Down " + std::to_string(scrolls)
                + " times. Re-finding the advance. Face the camera and keep still.");
            ui.advance.set_refinding();
            ui.status.set_text("Round " + std::to_string(round) + ": re-finding. Keep still.");
            ui.phase.set_text("Re-finding after the Pokedex");

            //  Blinks from before or during the menu are useless now.
            watchers[0]->discard_before(current_time());
            WallClock refit_start = current_time();
            double expect = model.round_cost + model.per_press * (double)scrolls;
            //  The first round runs on the prior, so it searches wide; later
            //  rounds look around the learned forecast first.
            uint64_t wide_low = now_count;
            uint64_t wide_high = model.rounds_seen.empty()
                ? now_count + 15000
                : now_count + (uint64_t)(expect * 2.0) + 3000;
            double threshold = recovery.thresholds.empty() ? -1 : recovery.thresholds[0];
            BlinkRecovery next;
            if (!model.rounds_seen.empty()){
                double margin = 300 + 0.2 * expect;
                //  The first blink can come a few ticks after the menu closes.
                uint64_t low = now_count + (uint64_t)std::max(expect - margin, 0.0);
                uint64_t high = now_count + (uint64_t)(expect + margin + natural_rate * 20);
                env.log("Fast advance: looking for the advance in " + std::to_string(low)
                    + " to " + std::to_string(high) + ".");
                next = reidentify_from_known_state(
                    env, context, watchers, callbacks, COLLECTION_DISPLAY, config,
                    known_state, high, low, threshold, NARROW_TIMEOUT, FAST_ADVANCE_REFIND_BLINKS
                );
                if (!next.success){
                    env.log("Fast advance: not found near the forecast (" + next.failure_reason
                        + "). Searching " + std::to_string(wide_low) + " to "
                        + std::to_string(wide_high) + ".", COLOR_ORANGE);
                }
            }
            if (!next.success){
                next = reidentify_from_known_state(
                    env, context, watchers, callbacks, COLLECTION_DISPLAY, config,
                    known_state, wide_high, wide_low, threshold, REIDENTIFY_TIMEOUT,
                    FAST_ADVANCE_REFIND_BLINKS
                );
            }
            if (!next.success){
                throw UserSetupError(env.logger(),
                    "Fast advance: the advance was not re-found after the Pokedex ("
                    + next.failure_reason + "). Run again with fewer Down presses in "
                    "the first round."
                );
            }
            recovery = std::move(next);
            uint64_t after = recovery.clock.advance_at(current_time());
            uint64_t gained = after > now_count ? after - now_count : 0;
            //  Standing still while the advance is re-found also advances it, about
            //  once a tick. Leave that out so only the Down presses are counted.
            double natural = seconds_since(refit_start) / spa;
            double from_dex = std::max((double)gained - natural, 0.0);
            model.add((double)scrolls, from_dex);
            ui.advance.set_advance(recovery.clock);
            ui.status.set_text("Fast advance round " + std::to_string(round) + " done");
            env.log("Fast advance: now at advance " + std::to_string(after) + ", "
                + std::to_string(gained) + " gained (about " + std::to_string((uint64_t)natural)
                + " of them while re-finding), " + std::to_string((uint64_t)from_dex)
                + " from " + std::to_string(scrolls) + " Down press(es). A round now looks like about "
                + std::to_string((int64_t)model.round_cost) + " + " + tostr_fixed(model.per_press, 1)
                + " a press.", COLOR_BLUE);
            STATE_DISPLAY.set_state(known_state, after);
            if (from_dex < 1){
                throw UserSetupError(env.logger(),
                    "Fast advance: the Pokedex does not seem to advance the RNG. Turn Fast "
                    "Advance off."
                );
            }
        }
        now_advance = recovery.clock.advance_at(current_time());
    }


    //  3. Pick the nearest advance that gives what is wanted.
    int64_t offset = total_offset;
    double lead_seconds = turn_seconds + latency_seconds + SAFETY_SECONDS;
    double seconds_per_advance = recovery.clock.tick_seconds / (double)recovery.clock.npcs;

    //  Leave room for the lead, one re-anchor interval, and the offset itself.
    uint64_t lead_advances = (uint64_t)std::ceil(
        (lead_seconds + std::chrono::duration<double>(config.reanchor_interval).count())
        / seconds_per_advance
    ) + 2;
    int64_t earliest_target = (int64_t)now_advance + (int64_t)lead_advances + offset;
    uint64_t search_min = earliest_target < 0 ? 0 : (uint64_t)earliest_target;
    uint64_t search_max = search_min
        + (uint64_t)((double)fx_MAX_WAIT_MINUTES * 60.0 / seconds_per_advance);

    BdspStaticSearcher searcher(recovery.state, tmpl, tsv, synchronize);
    env.log("Searching advances " + std::to_string(search_min) + " to "
        + std::to_string(search_max) + ".");
    std::vector<BdspRngHit> hits = searcher.scan(search_min, search_max, accept, true, &context);
    if (hits.empty()){
        TARGET_DISPLAY.set_note("Nothing matches within the wait limit.");
        throw UserSetupError(env.logger(),
            "No advance between " + std::to_string(search_min) + " and "
            + std::to_string(search_max) + " gives what you asked for. Loosen the filters "
            "or allow a longer wait."
        );
    }
    const BdspRngHit& hit = hits[0];
    uint64_t target = hit.advances;
    uint64_t press_advance = (uint64_t)((int64_t)target - offset);
    remember_aim(target, press_advance);
    TARGET_DISPLAY.set_target(hit.result, target);
    if (offset != 0){
        TARGET_DISPLAY.set_correction(offset);
    }
    double wait_seconds = std::chrono::duration<double>(
        recovery.clock.middle_of_advance(press_advance) - current_time()
    ).count();
    env.log("Target advance " + std::to_string(target) + ": " + hit.result.to_string(), COLOR_BLUE);
    env.log("Pressing A at advance " + std::to_string(press_advance) + ", in about "
        + tostr_fixed(wait_seconds / 60.0, 1) + " minutes.", COLOR_BLUE);
    ui.target.set_text("Target " + std::to_string(target)
        + " (final A at " + std::to_string(press_advance) + ")", COLOR_GREEN);
    ui.details.set_text(short_result(hit.result));
    ui.countdown.set_countdown(recovery.clock.middle_of_advance(press_advance)
        - std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(latency_seconds)));
    ui.phase.set_text("Waiting, re-checking blinks");

    if (timeline){
        TimelinePlan plan;
        plan.target = target;
        plan.buffer = sequence_start;
        plan.final_advance = press_advance;
        plan.prep = prep;
        plan.flute_walk_seconds = TIMELINE_FLUTE_WALK_SECONDS;
        plan.flute_a_presses = TIMELINE_FLUTE_A_PRESSES;
        plan.flute_seconds = flute_seconds;
        plan.up_only_seconds = TIMELINE_UP_ONLY_SECONDS;
        plan.latency_seconds = latency_seconds;
        plan.timed_a_presses = timed_a_presses;
        plan.backup_a_presses = TIMELINE_BACKUP_PRESSES;
        plan.backup_spacing_seconds = std::max(TIMELINE_BACKUP_SPACING_SECONDS, BACKUP_A_MIN_SPACING);
        plan.measured_model = true;
        plan.dry_run = DRY_RUN;
        run_timeline(env, context, watchers, callbacks, recovery, config, STATE_DISPLAY, ui, plan);
        return;
    }


    //  4. Hold, re-anchoring on the way, until it is nearly time.
    hold_and_reanchor(
        env, context, watchers, callbacks, recovery, config,
        press_advance, lead_seconds + seconds_per_advance / 2, STATE_DISPLAY
    );

    //  The re-anchors may have moved the clock, so aim from the latest one.
    WallClock press_at = recovery.clock.middle_of_advance(press_advance)
        - std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(latency_seconds)
        );
    WallClock turn_at = press_at - std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(turn_seconds)
    );
    if (current_time() > turn_at){
        double late = std::chrono::duration<double>(current_time() - turn_at).count();
        env.log("Running " + tostr_fixed(late, 3) + "s late for the press. It may land "
            "on a later advance.", COLOR_ORANGE);
    }
    ui.advance.set_advance(recovery.clock);
    ui.countdown.set_countdown(press_at);

    if (DRY_RUN){
        ui.phase.set_text("Dry run: no buttons");
        context.wait_until(press_at);
        env.log("Dry run: A would have been pressed now, at advance "
            + std::to_string(recovery.clock.advance_at(current_time() + std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(latency_seconds)
            ))) + ".", COLOR_BLUE);
        ui.countdown.set_text("Final A: dry run, not pressed", COLOR_YELLOW);
        return;
    }

    context.wait_until(turn_at);
    ui.phase.set_text("Clearing dialogue, then turning");
    run_prep(env, context, prep);
    context.wait_until(at_seconds(turn_at, prep.seconds()));
    turn(context, direction);
    context.wait_for_all_requests();
    ui.phase.set_text("Turned");
    hold_up(env, context, hold_up_seconds, mash_a_seconds, ui);
    press_lead_in(env, context, lead_in, ui);
    context.wait_until(press_at);
    press_timed_a(context, timed_a_presses);
    ui.countdown.set_text("Final A pressed", COLOR_GREEN);

    uint64_t pressed_on = recovery.clock.advance_at(press_at + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(latency_seconds)
    ));
    ui.advance.set_text("Final A at advance " + std::to_string(pressed_on)
        + " (aimed " + std::to_string(press_advance) + ")", COLOR_GREEN);
    ui.status.set_text("Finish the dialogue and catch it");
    env.log("Pressed A aiming at advance " + std::to_string(press_advance)
        + " (clock says " + std::to_string(pressed_on) + "). Target "
        + std::to_string(target) + ". Take it from here: finish the dialogue and catch it.",
        COLOR_BLUE);
    env.log("If the result is a different spread, find it in PokeFinder from the seeds above "
        "and add the difference to Encounter Offset.");
}


//  IV calculator.

static const EncounterPreset* ivcalc_preset(size_t encounter_value){
    if (encounter_value == PRESET_CUSTOM || encounter_value > std::size(ENCOUNTER_PRESETS)){
        return nullptr;
    }
    return &ENCOUNTER_PRESETS[encounter_value - 1];
}

void StaticEncounterRng::remember_seeds(uint64_t seed0, uint64_t seed1){
    LockGuard<Mutex> lg(m_last_lock);
    m_have_last_seeds = true;
    m_last_seed0 = seed0;
    m_last_seed1 = seed1;
}
void StaticEncounterRng::remember_aim(uint64_t target, uint64_t aim){
    LockGuard<Mutex> lg(m_last_lock);
    m_have_last_aim = true;
    m_last_target = target;
    m_last_aim = aim;
    IV_CALC.LAST_TARGET.set(target);
    IV_CALC.LAST_AIM.set(aim);
}

//  The "Information" box: the preset's name and base stats. A new preset also
//  fills in its level.
void StaticEncounterRng::update_iv_information(){
    size_t preset_value = ENCOUNTER_PRESET.current_value();
    const EncounterPreset* preset = ivcalc_preset(preset_value);
    if (preset == nullptr){
        IV_CALC.INFORMATION.set_text("<b>Pokemon:</b> none. The IV calculator needs an Encounter "
            "preset (Custom has no base stats).");
        return;
    }
    bool new_preset;
    {
        LockGuard<Mutex> lg(m_last_lock);
        new_preset = m_iv_level_preset != preset_value;
        m_iv_level_preset = preset_value;
    }
    if (new_preset){
        IV_CALC.LEVEL.set(preset->level);
    }
    const uint8_t* base = species_base_stats(preset->slug);
    std::string text = std::string("<b>Pokemon:</b> ") + preset->display
        + " (level " + std::to_string(preset->level) + ")<br><b>Base stats:</b> ";
    if (base == nullptr){
        text += "unknown";
    }else{
        for (size_t s = 0; s < 6; s++){
            text += std::string(s == 0 ? "" : ", ") + STAT_NAMES[s] + " " + std::to_string(base[s]);
        }
    }
    IV_CALC.INFORMATION.set_text(std::move(text));
}

void StaticEncounterRng::on_press(ButtonCell&){
    find_ivs();
}

void StaticEncounterRng::find_ivs(){
    const EncounterPreset* preset = ivcalc_preset(ENCOUNTER_PRESET.current_value());
    if (preset == nullptr){
        IV_CALC.IV_RESULT.set_text("<font color=\"red\">Pick an Encounter preset first: Custom "
            "has no base stats.</font>");
        IV_CALC.MATCHES.set_text("");
        return;
    }
    const uint8_t* base = species_base_stats(preset->slug);

    //  1. IV ranges.
    IvStatsAtLevel row;
    row.level = (uint8_t)IV_CALC.LEVEL == 0 ? preset->level : (uint8_t)IV_CALC.LEVEL;
    row.stats[0] = IV_CALC.HP;
    row.stats[1] = IV_CALC.ATTACK;
    row.stats[2] = IV_CALC.DEFENSE;
    row.stats[3] = IV_CALC.SPATK;
    row.stats[4] = IV_CALC.SPDEF;
    row.stats[5] = IV_CALC.SPEED;
    size_t nature = IV_CALC.NATURE.current_value();
    size_t characteristic = IV_CALC.CHARACTERISTIC.current_value();
    IvRanges ranges = compute_iv_ranges(base, nature, {row}, characteristic);

    //  Everything below also goes to the log, so a catch can be looked up later.
    Logger& logger = m_system.logger();
    {
        std::string line = std::string("IV calculator: ") + preset->display + ", level "
            + std::to_string(row.level) + ", "
            + (nature == NATURE_NONE ? std::string("any nature") : bdsp_nature_name((uint8_t)nature))
            + ", characteristic "
            + (characteristic == CHARACTERISTIC_NONE
                ? std::string("any")
                : std::string(CHARACTERISTIC_NAMES[(characteristic - 1) / 5][(characteristic - 1) % 5]))
            + ", stats";
        for (size_t s = 0; s < 6; s++){
            line += std::string(s == 0 ? " " : " / ") + std::to_string(row.stats[s]);
        }
        line += ". IVs:";
        for (size_t s = 0; s < 6; s++){
            line += std::string(s == 0 ? " " : " / ") + STAT_NAMES[s] + " " + mask_to_string(ranges.mask[s]);
        }
        logger.log(line + ".", COLOR_BLUE);
    }

    std::string ivs = "<b>Results (HP / Atk / Def / SpA / SpD / Spe):</b><br><font size=4><b>";
    std::string impossible;
    bool any_filter = nature != NATURE_NONE || characteristic != CHARACTERISTIC_NONE;
    for (size_t s = 0; s < 6; s++){
        ivs += (s == 0 ? "" : " / ") + mask_to_string(ranges.mask[s]);
        if (ranges.mask[s] == 0){
            impossible += impossible.empty() ? STAT_NAMES[s] : std::string(", ") + STAT_NAMES[s];
        }
        any_filter |= ranges.mask[s] != 0xffffffff;
    }
    ivs += "</b></font><br>Level " + std::to_string(row.level) + ", "
        + (nature == NATURE_NONE ? std::string("any nature") : bdsp_nature_name((uint8_t)nature)) + ".";
    if (!impossible.empty()){
        ivs += "<br><font color=\"red\">No IV fits " + impossible + ": check the stats, the level, "
            "the nature and the characteristic (stats must be with no EVs).</font>";
    }
    IV_CALC.IV_RESULT.set_text(std::move(ivs));
    if (!impossible.empty()){
        logger.log("IV calculator: no IV fits " + impossible + ". Check the stats, the level, the "
            "nature and the characteristic (stats must be with no EVs).", COLOR_RED);
        IV_CALC.MATCHES.set_text("");
        return;
    }
    if (!any_filter){
        IV_CALC.MATCHES.set_text("Enter the stats, the nature or the characteristic to look for "
            "matching advances.");
        return;
    }

    //  2. Matching advances.
    bool have_last_seeds;
    uint64_t last_seed0;
    uint64_t last_seed1;
    bool have_last_aim;
    uint64_t last_target;
    uint64_t last_aim;
    {
        LockGuard<Mutex> lg(m_last_lock);
        have_last_seeds = m_have_last_seeds;
        last_seed0 = m_last_seed0;
        last_seed1 = m_last_seed1;
        have_last_aim = m_have_last_aim;
        last_target = m_last_target;
        last_aim = m_last_aim;
    }
    //  The saved ones survive closing the program.
    if ((uint64_t)IV_CALC.LAST_TARGET != 0 && (uint64_t)IV_CALC.LAST_AIM != 0){
        have_last_aim = true;
        last_target = IV_CALC.LAST_TARGET;
        last_aim = IV_CALC.LAST_AIM;
    }

    //  Seeds: the calculator's boxes, else the last run's, else the panel's.
    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    std::string seed_source;
    if (!seed_box_empty(IV_CALC.SEED0) || !seed_box_empty(IV_CALC.SEED1)){
        if (!parse_seed_text(IV_CALC.SEED0, seed0) || !parse_seed_text(IV_CALC.SEED1, seed1)){
            IV_CALC.MATCHES.set_text("<font color=\"red\">Fill in both seeds as up to 16 hex "
                "digits each, or leave both empty.</font>");
            return;
        }
        seed_source = "entered here";
    }else if (have_last_seeds){
        seed0 = last_seed0;
        seed1 = last_seed1;
        seed_source = "from the last run";
    }else if (parse_seed_text(SEED0, seed0) && parse_seed_text(SEED1, seed1)){
        seed_source = "from the panel";
    }else{
        IV_CALC.MATCHES.set_text("<font color=\"red\">No seeds for the matching advances: enter "
            "them here or in the panel's Seed 0 and Seed 1.</font>");
        return;
    }

    //  Range.
    uint64_t from = IV_CALC.SEARCH_FROM;
    uint64_t to = IV_CALC.SEARCH_TO;
    if (from == 0 && to == 0){
        if (have_last_aim){
            from = last_target > 200 ? last_target - 200 : 0;
            to = last_target + 200;
        }else{
            to = 100000;
        }
    }
    if (to < from){
        IV_CALC.MATCHES.set_text("<font color=\"red\">To is before From.</font>");
        return;
    }
    const uint64_t MAX_SPAN = 1000000;
    bool capped = false;
    if (to - from > MAX_SPAN){
        to = from + MAX_SPAN;
        capped = true;
    }

    //  The encounter as the program generates it (Arceus and Palkia use their
    //  fixed TID/SID 0 and no Synchronize).
    BdspStaticTemplate tmpl;
    tmpl.species = preset->display;
    tmpl.level = preset->level;
    tmpl.guaranteed_ivs = preset->guaranteed_ivs;
    tmpl.ability_kind = preset->ability_kind;
    tmpl.gender_ratio = preset->gender_ratio;
    tmpl.shiny_locked = preset->shiny_locked;
    tmpl.roamer = preset->roamer;
    std::string slug = preset->slug;
    bool fixed = slug == "arceus" || slug == "palkia";
    uint16_t tsv = fixed ? 0 : (uint16_t)(((uint16_t)TID ^ (uint16_t)SID) >> 4);
    size_t sync = fixed ? NATURE_NONE : SYNCHRONIZE.current_value();
    BdspStaticSearcher searcher(
        xorshift128_state_from_seed_pair(seed0, seed1), tmpl, tsv,
        sync == NATURE_NONE ? BDSP_NO_SYNCHRONIZE : (uint8_t)sync
    );
    std::vector<BdspRngHit> hits = searcher.scan(from, to, [&](const BdspPokemonResult& result){
        if (nature != NATURE_NONE && result.nature != nature){
            return false;
        }
        for (size_t s = 0; s < 6; s++){
            if (!(ranges.mask[s] & (1u << result.ivs[s]))){
                return false;
            }
        }
        if (characteristic != CHARACTERISTIC_NONE && characteristic_of(result.ivs, result.ec) != characteristic){
            return false;
        }
        return true;
    });

    std::string text = "<b>Matching advances:</b><br>Seeds " + tostr_hex_padded(16, seed0) + " "
        + tostr_hex_padded(16, seed1) + " (" + seed_source + "), advances " + std::to_string(from)
        + " to " + std::to_string(to) + (capped ? " (capped at 1,000,000)" : "") + ".";
    if (have_last_aim){
        text += "<br>Last run: target " + std::to_string(last_target) + ", final A aimed at "
            + std::to_string(last_aim) + ".";
    }
    logger.log("IV calculator: matching advances for seeds " + tostr_hex_padded(16, seed0) + " "
        + tostr_hex_padded(16, seed1) + " (" + seed_source + "), advances " + std::to_string(from)
        + " to " + std::to_string(to) + (capped ? " (capped)" : "")
        + (preset->roamer ? ", roamer generation" : "")
        + (have_last_aim
            ? ". Last run: target " + std::to_string(last_target) + ", final A at " + std::to_string(last_aim)
            : std::string(". No last run saved"))
        + ": " + std::to_string(hits.size()) + " match(es).",
        hits.empty() ? COLOR_RED : COLOR_BLUE);
    if (hits.empty()){
        text += "<br><font color=\"red\"><b>No advance matches.</b> Check the stats, nature, "
            "characteristic, seeds and range.</font>";
        IV_CALC.MATCHES.set_text(std::move(text));
        return;
    }
    text += "<br><b>" + std::to_string(hits.size()) + " match(es):</b>";
    const size_t MAX_SHOWN = 40;
    for (size_t c = 0; c < hits.size() && c < MAX_SHOWN; c++){
        const BdspRngHit& hit = hits[c];
        const BdspPokemonResult& r = hit.result;
        size_t ch = characteristic_of(r.ivs, r.ec);
        text += "<br><b>Advance " + std::to_string(hit.advances) + "</b>: "
            + bdsp_nature_name(r.nature) + ", " + r.ivs.to_string() + ", "
            + (ch == CHARACTERISTIC_NONE ? std::string("?") : CHARACTERISTIC_NAMES[(ch - 1) / 5][(ch - 1) % 5])
            + ", " + (r.shiny == BdspShiny::None ? std::string("not shiny") : std::string(bdsp_shiny_name(r.shiny)) + " shiny");
        std::string where;
        if (have_last_aim){
            int64_t off = (int64_t)hit.advances - (int64_t)last_target;
            int64_t delay = (int64_t)hit.advances - (int64_t)last_aim;
            where = std::string(off > 0 ? "+" : "") + std::to_string(off)
                + " from the target, " + std::to_string(delay) + " after the aim";
            text += " <i>(" + where + ")</i>";
        }
        logger.log("IV calculator: advance " + std::to_string(hit.advances) + ": "
            + bdsp_nature_name(r.nature) + ", " + r.ivs.to_string() + ", "
            + (ch == CHARACTERISTIC_NONE ? std::string("?") : CHARACTERISTIC_NAMES[(ch - 1) / 5][(ch - 1) % 5])
            + ", " + (r.shiny == BdspShiny::None ? std::string("not shiny") : std::string(bdsp_shiny_name(r.shiny)) + " shiny")
            + (where.empty() ? std::string("") : " (" + where + ")") + ".",
            COLOR_BLUE);
    }
    if (hits.size() > MAX_SHOWN){
        text += "<br>... and " + std::to_string(hits.size() - MAX_SHOWN) + " more. Enter more stats "
            "or narrow the range.";
    }
    IV_CALC.MATCHES.set_text(std::move(text));
}


//  Here rather than by the constructor: StaticRngOverlay is only complete now.
StaticEncounterRng::~StaticEncounterRng(){
    m_rng_overlay.reset();
    IV_CALC.FIND.remove_listener(static_cast<ButtonListener&>(*this));
    ENCOUNTER_PRESET.remove_listener(*this);
    EYE_HEIGHT.remove_listener(*this);
    EYE_WIDTH.remove_listener(*this);
    EYE_Y.remove_listener(*this);
    EYE_X.remove_listener(*this);
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
}




}
}
}
