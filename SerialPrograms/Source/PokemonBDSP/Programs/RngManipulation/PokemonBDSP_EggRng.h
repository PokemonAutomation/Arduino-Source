/*  BDSP Egg RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_EggRng_H
#define PokemonAutomation_PokemonBDSP_EggRng_H

#include <stdint.h>
#include <string>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "Pokemon/Pokemon_BdspEggRng.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngOptions.h"
#include "PokemonBDSP/Options/PokemonBDSP_ShortcutDirection.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetAdvancer.h"
#include "PokemonBDSP_EggParentOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class EggRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    EggRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


enum class BdspEggCompatibility{
    Low,        //  "The two don't really seem to like each other."
    Medium,     //  "The two seem to get along."
    High,       //  "The two seem to get along very well."
};


class EggRng : public SingleSwitchProgramInstance{
public:
    using Descriptor = EggRng_Descriptor;
    EggRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    //  One attempt: what is known so far, passed between its steps.
    struct Attempt;

    BdspAttemptOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  The steps of an attempt, in order.
    //  Each returns false with a reason in Attempt::failure if the attempt should be abandoned.

    //  From the counter: use the Super Repel, leave the parents, and walk until the step
    //  before the egg check, which is when the repel runs out.
    bool prepare_egg_step(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Find the state and take the step that makes the egg on the target advance.
    bool take_egg_step(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Pick up the egg, timed to a target advance
    //  if the pickup decides something the filters care about.
    bool pick_up_egg(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    BdspAttemptOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  A shiny hatched: count it, and take a screenshot and video.
    BdspAttemptOutcome shiny_hatched(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  After an attempt, send a notification for a hit or a shiny.
    void notify_outcome(SingleSwitchProgramEnvironment& env, const Attempt& attempt, bool hit);


    //  Throws if the two parents cannot make an egg.
    Pokemon::BdspDaycare selected_daycare(Logger& logger) const;
    TargetAdvancerConfig advancer_config() const;

    //  Watch the eye and find the state. The player must face the camera.
    bool find_state(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  After a press, find the state again from a few blinks,
    //  or from scratch if that fails.
    bool find_state_again(
        SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt,
        uint64_t margin
    );

    //  With the blinks up, stop watching them
    //  and wait until just before the B press, when a direction starts being held.
    //  Returns false if that moment had already passed.
    bool wait_for_press(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

private:
    bool m_state_kept = false;      //  no reset since the last egg, so its state still holds

private:
    RngLanguageOption LANGUAGE;
    SimpleIntegerOption<uint16_t> TID;
    SimpleIntegerOption<uint16_t> SID;

    BdspEggParentOption PARENT_0;
    BdspEggParentOption PARENT_1;
    //  One of the two parents. Which one does not matter.
    StringSelectOption SPECIES;
    EnumDropdownOption<BdspEggCompatibility> COMPATIBILITY;
    BooleanCheckBoxOption OVAL_CHARM;
    BooleanCheckBoxOption MASUDA;
    BooleanCheckBoxOption SHINY_CHARM;

    RngStopConditionsOption FILTERS;

    //  Developer mode only, for calibrating.
    SimpleIntegerOption<uint16_t> PICKUP_ADVANCES;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    RngMaxResetsOption MAX_RESETS;
    SimpleIntegerOption<uint16_t> HITS_TO_COLLECT;
    SimpleIntegerOption<uint8_t> BOX_SLOTS_USED;
    EnumDropdownOption<ShortcutDirection> BIKE_DIRECTION;
    RngDexSearchAdvancesOption DEX_SEARCH_ADVANCES;

    RngTakeVideoOption TAKE_VIDEO;
    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    RngNotificationOption NOTIFICATION_HIT;
    RngNotificationOption NOTIFICATION_SHINY;
    EventNotificationsOption NOTIFICATIONS;

    //  After the options, since it keeps references to the displays.
    TargetAdvancer m_advancer;
};


}
}
}
#endif
