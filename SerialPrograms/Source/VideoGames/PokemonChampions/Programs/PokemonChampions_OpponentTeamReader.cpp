/*  Opponent Team Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonChampions/Inference/PokemonChampions_BattleFormatReader.h"
#include "VideoGames/PokemonChampions/Inference/PokemonChampions_TeamPreviewReader.h"
#include "PokemonChampions_OpponentTeamReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

using namespace Pokemon;


OpponentTeamReader_Descriptor::OpponentTeamReader_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonChampions:OpponentTeamReader",
        STRING_POKEMON + " Champions", "Opponent Team Reader",
        "Programs/PokemonChampions/OpponentTeamReader.html",
        "Start on the team preview screen to read your opponent's team, and open the 6v6 Damage Calculator of your team against it.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


OpponentTeamReader::OpponentTeamReader()
    : NOTIFICATION_OPPONENT_TEAM("Opponent Team", true, false, ImageAttachmentMode::PNG)
    , NOTIFICATIONS({
        &NOTIFICATION_OPPONENT_TEAM,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_STATIC(LINKS);
    PA_ADD_OPTION(NOTIFICATIONS);
}


void OpponentTeamReader::program(SingleSwitchProgramEnvironment& env, ProControllerContext&){
    LINKS.clear();

    VideoSnapshot screen = env.console.video().snapshot();
    std::array<std::string, TEAM_PREVIEW_SLOTS> team = read_opponent_team(env.console.logger(), screen);
    const BattleFormat format = read_battle_format(env.console.logger(), screen);

    bool any_read = false;
    for (const std::string& slug : team){
        any_read |= !slug.empty();
    }
    if (!any_read){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::NO_ERROR_REPORT,
            "No opponent " + STRING_POKEMON + " recognized. Start the program on the team preview screen.",
            env.console
        );
    }

    LINKS.show_and_send(env, env.console.logger(), NOTIFICATION_OPPONENT_TEAM, format, team, screen);
}



}
}
}
