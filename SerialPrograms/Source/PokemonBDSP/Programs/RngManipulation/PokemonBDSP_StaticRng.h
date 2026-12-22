/*  BDSP Static RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StaticRng_H
#define PokemonAutomation_PokemonBDSP_StaticRng_H

#include <stdint.h>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonFramework/Options/BoxOption.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BoxDrawing.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTargets.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetAdvancer.h"
#include "VideoGames/PokemonSwSh/Options/PokemonSwSh_BallSelectOption.h"
#include "PokemonBDSP_StaticEncounters.h"
#include "PokemonBDSP_StaticNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class StaticRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    StaticRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


enum class BdspStaticLead{
    None,
    Synchronize,
};

//  RNG for a Pokemon met in the overworld: Azelf, Uxie, Dialga or Palkia.
//  The state is found outside the cave or Spear Pillar, and the player walks in right away.
//  Inside, the Pokemon blinks as well, and its eye can't be watched,
//  so the state is placed again from the player's blinks alone (see PokemonBDSP_PokemonStateReidentifier).
//  A far target is brought closer by scrolling the Pokedex inside, as in the other programs.
class StaticRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = StaticRng_Descriptor;
    StaticRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    virtual void on_config_value_changed(void* object) override;

    //  One attempt: what is known so far, passed between its steps.
    struct Attempt;

    BdspAttemptOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    //  The steps of an attempt, in order.
    //  Each returns false with a reason in Attempt::failure if the attempt should be abandoned.

    //  Outside the cave, find the state from the blinks.
    bool find_state_outside(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Walk in and up to the Pokemon.
    bool walk_in(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  With the registered item menu up, place the state again from the player's blinks.
    bool find_state_inside(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Pick the soonest target, and keep watching until it is time to press.
    //  The press is timed for the moment the most guesses about the Pokemon's blinks agree on.
    bool aim_inside(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Close the menu and interact with the Pokemon, then keep watching the blinks with its dialogue box up.
    bool interact_with_pokemon(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Close the menu and step up to the Pokemon, leaving the blinks.
    //  Once its dialogue box is up, press A once, ready for the press that starts the battle.
    bool step_up_to_pokemon(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  With the Pokemon's dialogue box up, press A on time to start the battle.
    bool start_battle(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Check for a shiny, catch the Pokemon otherwise, and see which advance made it.
    BdspAttemptOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  Pick the soonest target, and scroll the Pokedex toward it if it is far.
    //  Returns false with a reason in Attempt::failure if there is none.
    bool choose_target(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Roughly when the press for the target is due, from how fast the state advances.
    WallClock estimate_press_time(const Attempt& attempt) const;
    //  "model" with the rolls the interaction adds, if it is still to come.
    //  It is counted the encounter's "interact_ahead_seconds" before "press_time".
    PokemonBlinkModel model_with_interaction(
        const PokemonBlinkModel& model, const Attempt& attempt, WallClock press_time
    ) const;
    //  "model" with the interaction's rolls counted after the first tick from "interact_time".
    PokemonBlinkModel model_with_interaction_at(const PokemonBlinkModel& model, WallClock interact_time) const;
    //  Log the odds the press would have if the interaction came at other times.
    //  This does not change when the program interacts.
    void log_odds_by_interact_time(SingleSwitchProgramEnvironment& env, const Attempt& attempt, double from_seconds) const;

    enum class PressPlan{
        Ready,          //  a press is planned
        NotYet,         //  the target is further ahead than the guesses can be followed
        Passed,         //  the target's press is already past
        TooManyGuesses,
    };
    //  Plan the press so the Pokemon is most likely made on the target,
    //  with the Pokemon made "from_seconds" after tick 0 or later.
    PressPlan plan_press(SingleSwitchProgramEnvironment& env, Attempt& attempt, double from_seconds);
    //  The earliest and latest moments the press plan looks at, in seconds after tick 0.
    double plan_from_seconds(const Attempt& attempt, WallClock now) const;
    double plan_to_seconds(const Attempt& attempt, double from_seconds) const;

    uint8_t synchronize_nature() const;
    bool keep_going_after_hit() const;
    TargetAdvancerConfig outside_advancer_config() const;
    TargetAdvancerConfig inside_advancer_config() const;
    BlinkRecoveryConfig inside_blink_config() const;
    PokemonBlinkModel inside_model() const;
    //  Advances from the press to the Pokemon being made, with the correction.
    uint64_t start_advances() const;

private:
    AdvancesCorrection m_correction;
    //  Where the target is met: the walk to it and the fixed eye boxes.
    const StaticEncounter* m_encounter = nullptr;

private:
    OCR::LanguageOCROption LANGUAGE;

    EnumDropdownOption<BdspRngTarget> POKEMON;
    EnumDropdownOption<BdspStaticLead> LEAD;
    IntegerEnumDropdownOption SYNCHRONIZE_NATURE;
    BdspRngFilterTable FILTERS;

    BoxOption EYE_BOX;
    BooleanCheckBoxOption DRAW_EYE_BOX;
    BoxConfirmButton USE_EYE_BOX;

    PokemonSwSh::PokemonBallSelectOption BALL_SELECT;

    SimpleIntegerOption<int8_t> ADVANCES_CORRECTION;
    BooleanCheckBoxOption AUTO_CORRECT;
    BooleanCheckBoxOption DEX_SCROLLING;
    SimpleIntegerOption<uint32_t> DEX_SEARCH_ADVANCES;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    SimpleIntegerOption<uint16_t> MAX_RESETS;
    BooleanCheckBoxOption KEEP_GOING_AFTER_HIT;     //  developer mode only

    BooleanCheckBoxOption TAKE_VIDEO;
    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    EventNotificationOption NOTIFICATION_HIT;
    EventNotificationOption NOTIFICATION_SHINY;
    EventNotificationsOption NOTIFICATIONS;

    //  After the options, since it keeps references to the displays.
    TargetAdvancer m_advancer;
};


}
}
}
#endif
