/*  Opponent Team Links
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_OpponentTeamLinks_H
#define PokemonAutomation_PokemonChampions_OpponentTeamLinks_H

#include <array>
#include <string>
#include "Common/Cpp/Options/BatchOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "VideoGames/PokemonChampions/Inference/PokemonChampions_BattleFormatReader.h"
#include "VideoGames/PokemonChampions/Inference/PokemonChampions_TeamPreviewReader.h"

namespace PokemonAutomation{

class EventNotificationOption;
class ProgramEnvironment;

namespace NintendoSwitch{
namespace PokemonChampions{


//  Links to open a damage calculator against the opponent's team.
class OpponentTeamLinks : public BatchOption{
public:
    OpponentTeamLinks();

    //  Remove the links of the last battle.
    void clear();

    //  Show the links in the options, and send them in a notification.
    //  `team`: form slugs from read_opponent_team().
    //  `screen`: the team preview screen.
    void show_and_send(
        ProgramEnvironment& env, Logger& logger, EventNotificationOption& notification,
        BattleFormat format, const std::array<std::string, TEAM_PREVIEW_SLOTS>& team,
        const ImageViewRGB32& screen
    );

private:
    StaticTextOption ROTOMLABS_LINK;
};



}
}
}
#endif
