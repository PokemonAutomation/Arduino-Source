/*  Shiny Hunt - Wild Zone Entrance
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonLZA_WildZoneEntrance_H
#define PokemonAutomation_PokemonLZA_WildZoneEntrance_H

#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "VideoGames/PokemonLA/Options/PokemonLA_ShinyDetectedAction.h"
#include "VideoGames/PokemonLZA/Options/PokemonLZA_ShinyDetectedAction.h"
#include "VideoGames/PokemonLZA/Resources/PokemonLZA_Locations.h"

namespace PokemonAutomation::NintendoSwitch::PokemonLZA {


class WildZoneOption : public EnumDropdownOption<Location>{
public:
    WildZoneOption();
};


class ShinyHunt_WildZoneEntrance_Descriptor : public SingleSwitchProgramDescriptor {
public:
    ShinyHunt_WildZoneEntrance_Descriptor();

    class Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


class ShinyHunt_WildZoneEntrance : public SingleSwitchProgramInstance, public ConfigOption::Listener{
public:
    using Descriptor = ShinyHunt_WildZoneEntrance_Descriptor;
    ShinyHunt_WildZoneEntrance();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    virtual void on_config_value_changed(void* object) override;

    WildZoneOption WILD_ZONE;
    IntegerEnumDropdownOption MOVEMENT;

    PokemonLA::ShinyRequiresAudioText SHINY_REQUIRES_AUDIO;
    MillisecondsOption WALK_TIME_IN_ZONE;
    BooleanCheckBoxOption RUNNING;
    SimpleIntegerOption<uint64_t> NUM_VISITS;

    ShinySoundDetectedActionOption SHINY_DETECTED;

    EventNotificationOption NOTIFICATION_STATUS;
    EventNotificationsOption NOTIFICATIONS;
};


}   //  namespace PokemonAutomation::NintendoSwitch::PokemonLZA
#endif
