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
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Options/Pokemon_NameSelectOption.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngOptions.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BoxDrawing.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTargets.h"
#include "PokemonBDSP_StaticEncounterAimer.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class StaticRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    StaticRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


//  RNG for a Pokemon met in the overworld: Azelf, Uxie, Dialga or Palkia.
//  The timing is in PokemonBDSP_StaticEncounterAimer.
class StaticRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = StaticRng_Descriptor;
    StaticRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    virtual void on_config_value_changed(void* object) override;

    BdspAttemptOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    //  Check for a shiny, catch the Pokemon otherwise, and see which advance made it.
    BdspAttemptOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, StaticEncounterAimer::Attempt& attempt);

    uint8_t synchronize_nature() const;
    bool keep_going_after_hit() const;

private:
    RngLanguageOption LANGUAGE;

    Pokemon::PokemonNameSelectOption POKEMON;
    RngSynchronizeOption LEAD_SYNCHRONIZE;
    RngSynchronizeNatureOption SYNCHRONIZE_NATURE;
    RngStopConditionsOption FILTERS;

    RngEyeBoxOption EYE_BOX;
    RngDrawEyeBoxOption DRAW_EYE_BOX;
    BoxConfirmButton USE_EYE_BOX;

    RngBallSelectOption BALL_SELECT;

    RngAdvancesCorrectionOption ADVANCES_CORRECTION;
    RngAutoCorrectOption AUTO_CORRECT;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    RngMaxResetsOption MAX_RESETS;
    RngDexSearchAdvancesOption DEX_SEARCH_ADVANCES;
    BooleanCheckBoxOption KEEP_GOING_AFTER_HIT;     //  developer mode only

    RngTakeVideoOption TAKE_VIDEO;
    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    RngNotificationOption NOTIFICATION_HIT;
    RngNotificationOption NOTIFICATION_SHINY;
    EventNotificationsOption NOTIFICATIONS;

    //  After the options, since it keeps references to them.
    StaticEncounterAimer m_aimer;
};


}
}
}
#endif
