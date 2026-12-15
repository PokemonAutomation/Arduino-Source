/*  BDSP Fishing RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_FishingRng_H
#define PokemonAutomation_PokemonBDSP_FishingRng_H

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
#include "PokemonBDSP/Options/PokemonBDSP_ShortcutDirection.h"
#include "PokemonBDSP/Rng/PokemonBDSP_BoxDrawing.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngAttempt.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngTools.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetChase.h"
#include "VideoGames/PokemonSwSh/Options/PokemonSwSh_BallSelectOption.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


class FishingRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    FishingRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


enum class BdspFishingRod{
    OldRod,
    GoodRod,
    SuperRod,
};

enum class BdspFishingLead{
    None,
    Synchronize,
    NoGuard,
};

//  Fishing makes a wild Pokemon in two steps.
//  Using the rod picks its species.
//  Reeling it in, with A on "Landed a Pokemon!", rolls everything else.
//  Each step is aimed at its own advance: the rod with the Pokedex and the blinks, as in Wild RNG,
//  and the reel-in by waiting in the dialogue box, where only the blinks can be watched.
class FishingRng : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = FishingRng_Descriptor;
    FishingRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    virtual void on_config_value_changed(void* object) override;

    //  One attempt: what is known so far, passed between its steps.
    struct Attempt;

    BdspAttemptOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    //  The steps of an attempt, in order.
    //  Each returns false with a reason in Attempt::failure if the attempt should be abandoned.

    //  Pick a rod advance with a wanted reel-in advance close after it,
    //  and wait until it is time to leave the blinks.
    bool reach_rod_target(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Use the rod on time from the item wheel, and wait until something bites or nothing does.
    //  Attempt::bite says which.
    bool use_rod(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool hook_bite(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  In "Landed a Pokemon!", find the state again and wait for the reel-in advance.
    bool reach_reel_target(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool reel_in(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  After a cast with no bite, find the state again to cast again.
    bool find_state_after_cast(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Check for a shiny, catch the Pokemon, read it, and log which advances made it.
    BdspAttemptOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  The rod's encounter table, or nullptr if the location has none.
    const std::vector<Pokemon::EncounterSlot>* find_slots() const;
    //  The rod's encounter table. Throws if the location has none.
    Pokemon::BdspWildArea selected_area(Logger& logger) const;
    //  Whether Feebas can take the place of any slot.
    bool feebas_possible() const;
    Pokemon::BdspLead selected_lead() const;

    //  Seconds until the Feebas tiles change, or -1 if the clock is not being set.
    double seconds_left_in_day() const;

    TargetChaseConfig rod_chase_config() const;
    TargetChaseConfig reel_chase_config() const;

    //  The reel-in advances can be from "low" to "high" after the rod's,
    //  counting from the advances each step rolls on.
    struct ReelWindow{
        uint64_t low = 0;
        uint64_t high = 0;
    };
    ReelWindow reel_window() const;

private:
    std::mutex m_species_lock;
    const std::vector<Pokemon::EncounterSlot>* m_species_slots = nullptr;
    bool m_species_feebas = false;

    WallClock m_clock_set_at;

private:
    OCR::LanguageOCROption LANGUAGE;
    EnumDropdownOption<BdspGameVersion> GAME_VERSION;

    StringSelectDatabase LOCATIONS_DATABASE;
    StringSelectOption LOCATION;
    EnumDropdownOption<BdspFishingRod> ROD;
    BooleanCheckBoxOption FEEBAS_TILE;
    EnumDropdownOption<ShortcutDirection> ROD_DIRECTION;

    EnumDropdownOption<BdspFishingLead> LEAD;
    IntegerEnumDropdownOption SYNCHRONIZE_NATURE;

    StringSelectDatabase SPECIES_DATABASE;
    StringSelectOption SPECIES;
    BdspRngFilterTable FILTERS;

    BoxOption EYE_BOX;
    BooleanCheckBoxOption DRAW_EYE_BOX;
    BoxConfirmButton USE_EYE_BOX;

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
    TargetChase m_chase;
};


}
}
}
#endif
