/*  BDSP Static Encounter Aimer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  For the programs that aim at a Pokemon met in the overworld:
 *  everything from finding the state outside to the timed A press next to the Pokemon.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StaticEncounterAimer_H
#define PokemonAutomation_PokemonBDSP_StaticEncounterAimer_H

#include <stdint.h>
#include <string>
#include <utility>
#include "Common/Cpp/Time.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "CommonFramework/Options/BoxOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BoxDrawing.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetAdvancer.h"
#include "PokemonBDSP_StaticEncounters.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The state is found outside the Pokemon's area or in the player's secret base,
//  and the player walks in right away.
//  Inside, the Pokemon blinks as well, but only the player's eye can be watched before interacting.
//  The state is placed again from the player's blinks (see PokemonBDSP_PokemonStateReidentifier).
//  A far target is brought closer by scrolling the Pokedex inside, as in the other programs.
class StaticEncounterAimer{
public:
    //  One attempt: what is known so far, passed between its steps.
    struct Attempt{
        explicit Attempt(BdspRngFilterSnapshot p_filters)
            : filters(std::move(p_filters))
        {}

        Pokemon::BdspStaticTemplate pokemon;
        BdspRngFilterSnapshot filters;
        TargetSearch search;

        //  The state advances are counted from:
        //  the one found outside, then the one after the last Pokedex trip inside.
        Pokemon::Xorshift128State base_state;
        uint64_t leave_advance = 0;

        uint64_t target = 0;
        BdspPokemonDetails target_result;
        //  The rolls taken when the Pokemon is made, for it to be made on the target.
        uint64_t rolls_wanted = 0;

        bool have_press = false;
        PokemonBlinkMoment moment;      //  when the Pokemon should be made
        WallClock press_time{};
        bool interacted = false;        //  the menu is closed and the Pokemon's dialogue box is up

        std::string failure;
    };

public:
    //  Keeps references to the options and displays.
    StaticEncounterAimer(
        BooleanCheckBoxOption& draw_eye_box, BoxConfirmButton& use_eye_box,
        BlinkCollectionDisplay& collection_display, RngStateDisplay& state_display, RngTargetDisplay& target_display
    );

    //  Call at the start of each run. "encounter" and "eye_box" must outlive it.
    //  "eye_box" is around the player's eye where the state is first found.
    void reset_run(
        const StaticEncounter& encounter, BoxOption& eye_box, uint8_t synchronize_nature,
        uint64_t dex_search_advances, int64_t correction
    );

    //  From where the game was saved, up to the timed A press.
    //  "attempt" needs its "pokemon" set.
    //  Returns false with a reason in Attempt::failure if the attempt should be abandoned.
    bool run(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  What "attempt" aimed at, for judge_static_attempt().
    StaticAttempt to_judge(const Attempt& attempt) const;

    TargetAdvancer& advancer(){ return m_advancer; }
    AdvancesCorrection& correction(){ return m_correction; }

private:
    //  The steps of an attempt, in order.
    //  Each returns false with a reason in Attempt::failure if the attempt should be abandoned.

    //  Outside the Pokemon's area or in the secret base, find the state from the blinks.
    bool find_state_outside(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Walk in and up to the Pokemon.
    bool walk_in(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  With the registered item menu up, place the state again from the player's blinks.
    bool find_state_inside(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Pick the soonest target, and keep watching until it is time to press.
    //  The press is timed for the moment the most guesses about the Pokemon's blinks agree on.
    bool aim_inside(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Close the menu and interact with the Pokemon, running up to it first for RunUp.
    //  Then keep watching the blinks with its dialogue box up.
    bool interact_with_pokemon(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Close the menu and step up to the Pokemon, leaving the blinks.
    //  Once its dialogue box is up, press A once, ready for the press that starts the battle.
    bool step_up_to_pokemon(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  With the Pokemon's dialogue box up, press A on time.
    //  For TimedTalk, close the menu first instead.
    bool press_a_on_time(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  Pick the soonest target, and scroll the Pokedex toward it if it is far.
    //  Returns false with a reason in Attempt::failure if there is none.
    bool choose_target(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Roughly when the press for the target is due, from how fast the state advances.
    WallClock estimate_press_time(const Attempt& attempt) const;
    //  The rolls the interaction adds, when made after tick "after_tick".
    PokemonBlinkExtraRolls interaction_rolls(uint64_t after_tick) const;
    //  The blink model with the interaction's rolls, if it is still to come.
    //  They are counted the encounter's "interact_ahead_seconds" before "press_time",
    //  or at "press_time" for TimedTalk.
    PokemonBlinkModel model_with_interaction(const Attempt& attempt, WallClock press_time) const;

    enum class PressPlan{
        Ready,          //  a press is planned
        NotYet,         //  the target is further ahead than the guesses can be followed
        Passed,         //  the target's press is already past
        TooManyGuesses,
    };
    //  Plan the press so the Pokemon is most likely made on the target.
    PressPlan plan_press(SingleSwitchProgramEnvironment& env, Attempt& attempt);
    //  The earliest the Pokemon can be made with the time left, in seconds after tick 0.
    double plan_from_seconds(const Attempt& attempt) const;

    //  Whether to keep watching the Pokemon's own blinks before planning the press,
    //  since the guesses about the rolls the interaction added don't agree yet.
    bool waiting_to_settle(const Attempt& attempt) const;

private:
    BooleanCheckBoxOption& m_draw_eye_box;
    BoxConfirmButton& m_use_eye_box;
    RngStateDisplay& m_state_display;
    RngTargetDisplay& m_target_display;

    //  Where the target is met: the walk to it and the fixed eye boxes.
    const StaticEncounter* m_encounter = nullptr;
    //  The player's eye where the state is first found.
    BoxOption* m_eye_box = nullptr;
    uint8_t m_synchronize_nature = Pokemon::BDSP_NO_SYNCHRONIZE;
    uint64_t m_dex_search_advances = 0;
    AdvancesCorrection m_correction;

    TargetAdvancer m_advancer;
};


}
}
}
#endif
