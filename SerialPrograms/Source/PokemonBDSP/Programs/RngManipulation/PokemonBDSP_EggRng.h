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
#include "Common/Cpp/Options/GroupOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"
#include "Pokemon/Pokemon_BdspEggRng.h"
#include "PokemonBDSP/Options/PokemonBDSP_RngFilter.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDisplays.h"
#include "PokemonBDSP/Rng/PokemonBDSP_TargetChase.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


class EggRng_Descriptor : public SingleSwitchProgramDescriptor{
public:
    EggRng_Descriptor();

    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


enum class BdspEggParentItem{
    None,
    Everstone,
    DestinyKnot,
};

enum class BdspEggCompatibility{
    Low,        //  "The two don't really seem to like each other."
    Medium,     //  "The two seem to get along."
    High,       //  "The two seem to get along very well."
};

enum class BdspEggOutcome{
    Abandoned,
    Missed,
    Hit,
    //  The egg seed was hit, but what the pickup decides cannot be checked here.
    HitUnchecked,
    //  A shiny hatched. The game is not saved, so the program stops here.
    ShinyHatched,
};


//  One parent, as it is in the party.
class BdspEggParentOption : public GroupOption{
public:
    explicit BdspEggParentOption(std::string label);

    Pokemon::BdspEggParent parent() const;

public:
    EnumDropdownOption<Pokemon::BdspEggParentKind> KIND;
    SimpleIntegerOption<uint8_t> IV_HP;
    SimpleIntegerOption<uint8_t> IV_ATK;
    SimpleIntegerOption<uint8_t> IV_DEF;
    SimpleIntegerOption<uint8_t> IV_SPATK;
    SimpleIntegerOption<uint8_t> IV_SPDEF;
    SimpleIntegerOption<uint8_t> IV_SPEED;
    IntegerEnumDropdownOption ABILITY;
    IntegerEnumDropdownOption NATURE;
    EnumDropdownOption<BdspEggParentItem> ITEM;
};


class EggRng : public SingleSwitchProgramInstance{
public:
    using Descriptor = EggRng_Descriptor;
    EggRng();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    //  One attempt: what is known so far, passed between its steps.
    struct Attempt;

    BdspEggOutcome run_attempt(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

    //  The steps of an attempt, in order. Each returns false with a reason in
    //  Attempt::failure if the attempt should be abandoned.

    //  From the counter: use the Super Repel, leave the parents, and walk until the step
    //  before the egg check, which is when the repel runs out.
    bool prepare_egg_step(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Find the state and take the step that makes the egg on the target advance.
    bool take_egg_step(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  Pick up the egg, timed to a target advance if the pickup decides something the
    //  filters care about.
    bool pick_up_egg(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    bool hatch(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    BdspEggOutcome check_outcome(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);
    //  A shiny hatched: count it, and save a screenshot.
    BdspEggOutcome shiny_hatched(SingleSwitchProgramEnvironment& env, Attempt& attempt);

    BdspEggOutcome abandon(SingleSwitchProgramEnvironment& env, const std::string& reason);

    //  After a hatch: put the hatched Pokemon in "box_slot" of the box, counted from 0
    //  across each row, go back into the Day Care, take the parent back and save. This is
    //  where the program starts. Throws if any of that fails.
    void keep_egg(SingleSwitchProgramEnvironment& env, ProControllerContext& context, uint8_t box_slot);

    Pokemon::BdspDaycare selected_daycare(Logger& logger) const;
    uint16_t tsv() const;
    TargetChaseConfig chase_config(double lead_seconds) const;

    //  Watch the eye and find the state. The player must face the camera.
    bool find_state(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

    //  With the blinks up, stop watching them and wait until just before the pickup's B
    //  press, when down starts being held. Returns false if that moment had already passed.
    bool wait_for_press(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Attempt& attempt);

private:
    VideoSnapshot m_shiny_screenshot;   //  of the last shiny hatched, for the notification
    bool m_hatched = false;         //  the current attempt's egg hatched
    bool m_state_kept = false;      //  no reset since the last egg, so its state still holds
    //  The egg the current attempt aimed for, and whether its pickup was aimed.
    Pokemon::BdspPokemonResult m_aimed;
    bool m_pickup_aimed = false;

private:
    OCR::LanguageOCROption LANGUAGE;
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

    BdspRngFilterTable FILTERS;

    //  Developer mode only, for calibrating.
    SimpleIntegerOption<uint16_t> PICKUP_ADVANCES;

    BlinkCollectionDisplay COLLECTION_DISPLAY;
    RngStateDisplay STATE_DISPLAY;
    RngTargetDisplay TARGET_DISPLAY;

    SimpleIntegerOption<uint16_t> MAX_RESETS;
    SimpleIntegerOption<uint16_t> HITS_TO_COLLECT;
    SimpleIntegerOption<uint8_t> BOX_SLOTS_USED;
    SimpleIntegerOption<uint32_t> DEX_SEARCH_ADVANCES;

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
