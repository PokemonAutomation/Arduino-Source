/*  BDSP Wild RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_WildRng_H
#define PokemonAutomation_PokemonBDSP_WildRng_H

#include <stddef.h>
#include <stdint.h>
#include <mutex>
#include <string>
#include <vector>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonFramework/Options/BoxOption.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_EncountersDatabase.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BoxDrawing.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetAdvancer.h"
#include "VideoGames/PokemonSwSh/Options/PokemonSwSh_BallSelectOption.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


class WildRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    WildRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


enum class BdspWildEncounter{
    Grass,
    Surfing,
};

enum class BdspTimeOfDay{
    Morning,
    Day,
    Night,
};

//  The hours a time of day lasts, from "start" up to "end". "end" can be past midnight.
struct BdspHourRange{
    uint8_t start;
    uint8_t end;
};

enum class BdspWildLead{
    None,
    Synchronize,
};

class WildRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = WildRng_Descriptor;
    WildRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    virtual void on_config_value_changed(void* object) override;

    struct Attempt;

    BdspAttemptOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    TargetAdvancerConfig advancer_config() const;

    bool reach_target(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool use_honey(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    BdspAttemptOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  The encounter table the options pick out for "time_of_day",
    //  or nullptr if the location has none.
    const std::vector<Pokemon::EncounterSlot>* find_slots(BdspTimeOfDay time_of_day) const;
    //  The encounter table the options pick out. Throws if the location has none.
    Pokemon::BdspWildArea selected_area(Logger& logger) const;
    Pokemon::BdspLead selected_lead() const;

    //  Handling targets where time of day matters
    BdspHourRange time_of_day_hours() const;
    bool time_of_day_matters() const;
    double seconds_left_in_time_of_day() const;

    bool wanted(const BdspRngFilterSnapshot& filters, const Pokemon::BdspWildArea& area,
        const std::string& species, const Pokemon::BdspWildResult& result) const;

private:
    ResetClock m_clock;
    AdvancesCorrection m_correction;
    std::mutex m_species_lock;
    const std::vector<Pokemon::EncounterSlot>* m_species_slots = nullptr;

private:
    OCR::LanguageOCROption LANGUAGE;
    EnumDropdownOption<BdspGameVersion> GAME_VERSION;

    StringSelectDatabase LOCATIONS_DATABASE;
    StringSelectOption LOCATION;
    EnumDropdownOption<BdspWildEncounter> ENCOUNTER;
    EnumDropdownOption<BdspTimeOfDay> TIME_OF_DAY;
    BooleanCheckBoxOption SWARM;

    EnumDropdownOption<BdspWildLead> LEAD;
    IntegerEnumDropdownOption SYNCHRONIZE_NATURE;

    StringSelectDatabase SPECIES_DATABASE;
    StringSelectOption SPECIES;
    BdspRngFilterTable FILTERS;

    BoxOption EYE_BOX;
    BooleanCheckBoxOption DRAW_EYE_BOX;
    BoxConfirmButton USE_EYE_BOX;
    SimpleIntegerOption<uint8_t> HUMANOIDS;
    SimpleIntegerOption<int8_t> ADVANCES_CORRECTION;
    BooleanCheckBoxOption AUTO_CORRECT;

    PokemonSwSh::PokemonBallSelectOption BALL_SELECT;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    SimpleIntegerOption<uint16_t> MAX_RESETS;
    SimpleIntegerOption<uint32_t> DEX_SEARCH_ADVANCES;

    BooleanCheckBoxOption SET_CLOCK;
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
