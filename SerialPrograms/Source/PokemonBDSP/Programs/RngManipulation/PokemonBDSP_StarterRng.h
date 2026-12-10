/*  BDSP Starter RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_StarterRng_H
#define PokemonAutomation_PokemonBDSP_StarterRng_H

#include <stdint.h>
#include <vector>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_NatureChecker.h"
#include "Pokemon/Options/Pokemon_NameSelectOption.h"
#include "Pokemon/Options/Pokemon_StatsHuntFilter.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP_StarterNavigation.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class BdspStartPoint{
    Lakefront,
    Bedroom,
};


struct BdspSkipResult{
    bool success = false;
    Pokemon::Xorshift128State state;
    uint64_t target_advance = 0;
    uint64_t buffer = 0;
    std::string failure_reason;
};


enum class BdspAttemptOutcome{
    Abandoned,
    Missed,
    Hit,
    Unverifiable,
};


class StarterRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    StarterRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


class StarterRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = StarterRng_Descriptor;
    StarterRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    virtual void on_config_value_changed(void* object) override;

    //  One attempt: what is known so far, passed between its steps.
    struct Attempt;

    BdspAttemptOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    //  The steps of an attempt at the lake, in order. Each returns false with a reason in
    //  Attempt::failure if the attempt should be abandoned.
    bool watch_lake_eyes(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool solve_lake_state(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool choose_target(SingleSwitchProgramEnvironment& env, Attempt& attempt);
    //  Returns false if the state moved, which means going back to choose_target().
    bool hold_for_press(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool run_timeline(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    BdspAttemptOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    BdspAttemptOutcome abandon(SingleSwitchProgramEnvironment& env, const std::string& reason);

    //  Takes a snapshot rather than the table: the table clones itself on every query,
    //  which a scan over millions of advances cannot afford.
    static bool wanted(
        const BdspRngFilterSnapshot& filters, const Pokemon::BdspPokemonResult& pokemon
    );

    BdspSkipResult skip_advances_from_bedroom(
        SingleSwitchProgramEnvironment& env, ProControllerContext& context
    );

    //  Added to the advances between accepting the starter and it being made.
    AdvancesCorrection m_correction;

private:
    OCR::LanguageOCROption LANGUAGE;
    EnumDropdownOption<BdspStartPoint> START_POINT;
    Pokemon::PokemonNameSelectOption STARTER;

    BdspRngFilterTable FILTERS;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    SimpleIntegerOption<uint16_t> MAX_RESETS;
    SimpleIntegerOption<uint16_t> MAX_TARGET_WAIT_MINUTES;
    SimpleIntegerOption<uint16_t> MAX_SKIP_MINUTES;
    SimpleIntegerOption<int8_t> ADVANCES_CORRECTION;
    BooleanCheckBoxOption AUTO_CORRECT;


    BooleanCheckBoxOption TAKE_VIDEO;
    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    EventNotificationOption NOTIFICATION_SHINY;
    EventNotificationsOption NOTIFICATIONS;
};


}
}
}
#endif
