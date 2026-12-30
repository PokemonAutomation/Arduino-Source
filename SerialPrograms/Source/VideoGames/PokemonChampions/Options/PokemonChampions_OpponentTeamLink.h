/*  Opponent Team Link
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonChampions_OpponentTeamLink_H
#define PokemonAutomation_PokemonChampions_OpponentTeamLink_H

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


//  Link to open a damage calculator against the opponent's team.
class OpponentTeamLink : public BatchOption{
public:
    OpponentTeamLink();

    //  Remove the link of the last battle.
    void clear();

    //  Show the link in the options, and send it in a notification.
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
