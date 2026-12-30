/*  Opponent Team Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_OpponentTeamReader_H
#define PokemonAutomation_PokemonChampions_OpponentTeamReader_H

#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "VideoGames/PokemonChampions/Options/PokemonChampions_OpponentTeamLink.h"

namespace PokemonAutomation{

template <typename Type> class ControllerContext;

namespace NintendoSwitch{

class ProController;
using ProControllerContext = ControllerContext<ProController>;

namespace PokemonChampions{


class OpponentTeamReader_Descriptor : public SingleSwitchProgramDescriptor{
public:
    OpponentTeamReader_Descriptor();
};


class OpponentTeamReader : public SingleSwitchProgramInstance{
public:
    using Descriptor = OpponentTeamReader_Descriptor;
    OpponentTeamReader();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    OpponentTeamLink LINK;

    EventNotificationOption NOTIFICATION_OPPONENT_TEAM;
    EventNotificationsOption NOTIFICATIONS;
};



}
}
}
#endif
