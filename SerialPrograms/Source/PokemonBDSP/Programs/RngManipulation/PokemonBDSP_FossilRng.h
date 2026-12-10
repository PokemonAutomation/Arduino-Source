/*  BDSP Fossil RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_FossilRng_H
#define PokemonAutomation_PokemonBDSP_FossilRng_H

#include <stdint.h>
#include <string>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Options/Pokemon_NameSelectOption.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetChase.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


class FossilRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    FossilRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


enum class BdspFossilOutcome{
    Abandoned,
    Missed,
    Hit,
    Unverifiable,
};


class FossilRng : public SingleSwitchProgramInstance{
public:
    using Descriptor = FossilRng_Descriptor;
    FossilRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    //  One attempt: what is known so far, passed between its steps.
    struct Attempt;

    BdspFossilOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    //  The steps of an attempt, in order. Each returns false with a reason in
    //  Attempt::failure if the attempt should be abandoned.

    //  Watch the player's eye and find the state.
    bool find_state(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Pick a target and wait until it is time to leave the blinks.
    bool reach_target(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Talk to the receptionist up to the last A press, then press it on time.
    bool accept_fossil(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Read the new party member's summary and see which advance it came from.
    BdspFossilOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    BdspFossilOutcome abandon(SingleSwitchProgramEnvironment& env, const std::string& reason);

    //  The selected fossil. Throws if there is no data for it.
    Pokemon::BdspStaticTemplate selected_fossil(Logger& logger) const;
    TargetChaseConfig chase_config() const;
    //  Advances from the last A press to the Pokemon being made, with the correction.
    uint64_t accept_advances() const;

private:
    AdvancesCorrection m_correction;
    VideoSnapshot m_shiny_screenshot;   //  of the summary when a shiny was read, for the notification

private:
    OCR::LanguageOCROption LANGUAGE;
    Pokemon::PokemonNameSelectOption FOSSIL;
    BdspRngFilterTable FILTERS;

    SimpleIntegerOption<int8_t> ADVANCES_CORRECTION;
    BooleanCheckBoxOption AUTO_CORRECT;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    SimpleIntegerOption<uint16_t> MAX_RESETS;
    SimpleIntegerOption<uint32_t> DEX_SEARCH_ADVANCES;

    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    EventNotificationOption NOTIFICATION_HIT;
    EventNotificationsOption NOTIFICATIONS;

    //  After the options, since it keeps references to the displays.
    TargetChase m_chase;
};


}
}
}
#endif
