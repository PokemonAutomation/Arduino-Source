/*  Slot Machine Farmer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Plays the Celadon Game Corner slot machines (LeafGreen) with a solved press policy. The machine picks a
 *  hidden outcome ("bias") when the spin starts; for the cherry and Magnemite/Shellder biases reels 2 and 3 stop
 *  exactly where they are pressed, so lining up 7s there turns those spins into 7-7-7 jackpots.
 */

#ifndef PokemonAutomation_PokemonFRLG_SlotMachineFarmer_H
#define PokemonAutomation_PokemonFRLG_SlotMachineFarmer_H

#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "NintendoSwitch/Options/NintendoSwitch_GoHomeWhenDoneOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

class SlotMachineFarmer_Descriptor : public SingleSwitchProgramDescriptor{
public:
    SlotMachineFarmer_Descriptor();
    struct Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};

class SlotMachineFarmer : public SingleSwitchProgramInstance{
public:
    using Descriptor = SlotMachineFarmer_Descriptor;
    SlotMachineFarmer();
    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;
    virtual void start_program_border_check(
        VideoStream& stream,
        FeedbackType feedback_type
    ) override{}

private:
    StaticTextOption DESCRIPTION;
    DeferredStopButtonOption STOP_AFTER_CURRENT;
    SimpleIntegerOption<uint32_t> NUM_SPINS;
    SimpleIntegerOption<uint32_t> START_COINS;
    SimpleIntegerOption<uint32_t> STOP_AT_COINS;
    SimpleIntegerOption<int32_t> PRESS_OFFSET;
    BooleanCheckBoxOption AUTO_CALIBRATE;
    BooleanCheckBoxOption FAST_PAYOUT;
    BooleanCheckBoxOption SAVE_DEBUG_FRAMES;
    GoHomeWhenDoneOption GO_HOME_WHEN_DONE;

    EventNotificationOption NOTIFICATION_STATUS_UPDATE;
    EventNotificationsOption NOTIFICATIONS;
};

}
}
}
#endif
