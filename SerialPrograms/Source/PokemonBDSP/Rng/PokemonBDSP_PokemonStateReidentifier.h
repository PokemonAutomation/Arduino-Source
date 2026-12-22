/*  BDSP State Reidentifier, Where a Pokemon Blinks
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_PokemonStateReidentifier_H
#define PokemonAutomation_PokemonBDSP_PokemonStateReidentifier_H

#include <stddef.h>
#include <stdint.h>
#include <array>
#include <compare>
#include <string>
#include <utility>
#include <vector>
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP_BlinkModel.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Where Pokemon models blink as well as humanoids.
//  Humanoids roll once a tick, in slot order.
//  A Pokemon rolls each time it blinks, and that roll sets the time until its next blink.
//  A Pokemon's eye is not watched, so when it blinks has to be worked out from the humanoids' blinks.
//
//  Times are in seconds after tick 0, and tick k happens at k * tick_seconds.
//  A Pokemon blink after tick k - 1 and no later than tick k rolls just before tick k's humanoids.


const size_t BDSP_MAX_POKEMON = 4;


//  Rolls the player made happen by interacting with the Pokemon.
//  They come right after tick "after_tick"'s rolls, before anything in the next tick.
//  The Pokemon turns to face the player then, and its blink timer starts over.
//  Until later blinks settle the count, each from "least" to "most" is as likely,
//  or none were added at all, with the chance "none_chance".
struct PokemonBlinkExtraRolls{
    uint64_t after_tick = 0;
    uint32_t least = 1;
    uint32_t most = 1;
    double none_chance = 0;

    bool settled() const{ return least == most && none_chance == 0; }
    void settle(uint32_t count){
        least = count;
        most = count;
        none_chance = 0;
    }
};

struct PokemonBlinkModel{
    uint8_t humanoids = 1;
    uint8_t pokemon = 1;
    double tick_seconds = BDSP_HUMANOID_TICK_SECONDS;

    //  How far a tick's measured time may be off.
    //  Over a long wait, the ticks wander from a straight line by up to about 0.09 s.
    //  A Pokemon blink this close to a tick is tried on both sides of it.
    double edge_seconds = 0.07;

    //  The game acts on whole frames, so each Pokemon blink can come up to a frame late.
    double frame_seconds = 1.0 / 30;

    //  Rolls the player added, in order of tick.
    std::vector<PokemonBlinkExtraRolls> extra_rolls;

    //  How many advances a second there are on average.
    double advances_per_second() const;
    //  The rolls the player added right after tick "tick".
    uint64_t extra_rolls_after(uint64_t tick) const;
    //  The rolls added right after tick "tick" whose count is not settled yet, or nullptr.
    const PokemonBlinkExtraRolls* unsettled_rolls(uint64_t tick) const;
    //  Whether the player interacted with the Pokemon right after tick "tick".
    bool interacted_after(uint64_t tick) const;
};


//  When a Pokemon's next blink can happen: after "earliest", and no later than "latest".
struct PokemonBlinkWindow{
    double earliest = 0;
    double latest = 0;

    auto operator<=>(const PokemonBlinkWindow&) const = default;
};


//  One way the Pokemon's blinks could be going.
//  Advances are counted from the known state.
struct PokemonBlinkGuess{
    uint64_t first_advance = 0;     //  tick 0's first humanoid roll
    uint64_t next_advance = 0;      //  the next roll after the ticks stepped through
    uint64_t next_tick = 0;         //  the next tick to step through
    uint8_t pokemon = 0;
    std::array<PokemonBlinkWindow, BDSP_MAX_POKEMON> windows{};  //  sorted, first "pokemon" used

    //  How likely this guess is, compared with the others.
    //  When a window crosses a tick, each side gets the share of the window on its side,
    //  as a blink is as likely anywhere in its window.
    double weight = 1;
};


//  The blinks one humanoid eye showed, as ticks counted from tick 0.
//  Every tick from 0 up to the request's "ticks" is checked, so a tick with no blink here means the eye did not blink.
struct PokemonBlinkEye{
    uint8_t slot = 0;
    std::vector<uint64_t> blink_ticks;  //  increasing
    std::vector<BlinkType> types;       //  one per blink, or empty to ignore single and double
};


//  Ticks from "first" to "last" when the eyes were not watched, such as while interacting with the Pokemon.
//  Anything fits them.
struct PokemonBlinkUnwatched{
    uint64_t first = 0;
    uint64_t last = 0;
};


struct PokemonReidentifyRequest{
    Pokemon::Xorshift128State base_state;

    //  The range to search for tick 0's first humanoid roll.
    uint64_t search_min = 0;
    uint64_t search_max = 100000;

    PokemonBlinkModel model;

    //  Tick 0 should hold a blink, which rules out most starts at once.
    std::vector<PokemonBlinkEye> eyes;
    uint64_t ticks = 0;     //  ticks 0 to ticks - 1 were watched

    std::vector<PokemonBlinkUnwatched> unwatched;

    //  More than this many ways for one start to play out is too many to follow.
    size_t max_guesses = 20000;
};


struct PokemonReidentifyResult{
    bool success = false;
    bool ambiguous = false;
    size_t starts_found = 0;    //  stops counting after a few
    //  Starts that fit, but only differ before the blinks seen, so they were taken as one.
    size_t merged_starts = 0;

    //  Every way the Pokemon's blinks fit the blinks seen.
    //  On success these share a start, but the Pokemon's timing may still be uncertain.
    std::vector<PokemonBlinkGuess> guesses;

    std::string failure_reason;
};


//  Find where tick 0 is, counted from the known state, when Pokemon blink as well.
PokemonReidentifyResult reidentify_advances_with_pokemon(const PokemonReidentifyRequest& request);


//  A moment when the rolls taken so far should be a given number,
//  such as when a Pokemon is made some time after a press.
struct PokemonBlinkMoment{
    bool found = false;
    //  Every guess has already taken more rolls than wanted when the search starts.
    bool passed = false;
    //  Seconds after tick 0.
    double seconds = 0;
    //  How many guesses surely have taken the wanted number of rolls by then.
    size_t agreeing = 0;
    size_t guesses = 0;
    //  The share of the guesses' weight that agrees, from 0 to 1.
    double odds = 0;
    //  How far the moment can move either way and still have as many guesses agree.
    double slack_seconds = 0;
};

//  The moment from "from_seconds" to "to_seconds" when the guesses are likeliest to have taken exactly "rolls" rolls,
//  counting the rolls from the known state.
//  A guess only counts when no roll of its can happen within "margin_seconds" of the moment.
//  Of the best moments, it is the middle of the longest stretch of them, and the soonest such stretch.
//  The guesses are followed with nothing to check them against, so they can grow too many to follow.
//  If "cut_short" is set, the moments up to there are used, and it is set to true.
//  When the real moment may be up to "spread_seconds" either side of the one aimed at,
//  the odds are averaged over that span, so moments with room on both sides are preferred.
//  Returns false if there are too many guesses to follow before "from_seconds",
//  or before "to_seconds" when "cut_short" is not set.
bool pick_pokemon_blink_moment(
    const Pokemon::Xorshift128State& base_state,
    const PokemonBlinkModel& model,
    const std::vector<PokemonBlinkGuess>& guesses,
    uint64_t rolls,
    double from_seconds,
    double to_seconds,
    double margin_seconds,
    PokemonBlinkMoment& moment,
    size_t max_guesses = 20000,
    bool* cut_short = nullptr,
    double spread_seconds = 0
);


}
}
}
#endif
