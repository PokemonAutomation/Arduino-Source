/*  Match Logger
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_MatchLogger_H
#define PokemonAutomation_PokemonChampions_MatchLogger_H

#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "CommonFramework/Notifications/EventNotificationsTable.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"
#include "VideoGames/PokemonChampions/Options/PokemonChampions_OpponentTeamLink.h"

namespace PokemonAutomation{

template <typename Type> class ControllerContext;

namespace NintendoSwitch{

class ProController;
using ProControllerContext = ControllerContext<ProController>;

namespace PokemonChampions{


class MatchLogger_Descriptor : public SingleSwitchProgramDescriptor{
public:
    MatchLogger_Descriptor();
};


class MatchLogger : public SingleSwitchProgramInstance{
public:
    using Descriptor = MatchLogger_Descriptor;
    MatchLogger();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    //  Wait for the next team preview, then log that match.
    void log_match(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

private:
    OpponentTeamLink LINK;
    OCR::LanguageOCROption LANGUAGE;
    BooleanCheckBoxOption SAVE_TRAINING_FRAMES;

    EventNotificationOption NOTIFICATION_OPPONENT_TEAM;
    EventNotificationOption NOTIFICATION_MATCH_LOG;
    EventNotificationsOption NOTIFICATIONS;
};



}
}
}
#endif
