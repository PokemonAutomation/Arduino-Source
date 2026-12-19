/*  Opponent Team Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include <string_view>
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "Pokemon/Pokemon_Strings.h"
#include "VideoGames/PokemonChampions/Inference/PokemonChampions_TeamPreviewReader.h"
#include "PokemonChampions_OpponentTeamReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{

using namespace Pokemon;


//  The 6v6 damage matrix web page. It reads the opponent's team from its URL:
//  "?opp=slug1,slug2,...".
constexpr std::string_view DAMAGE_MATRIX_URL = "http://82.66.109.187/";


OpponentTeamReader_Descriptor::OpponentTeamReader_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonChampions:OpponentTeamReader",
        STRING_POKEMON + " Champions", "Opponent Team Reader",
        "Programs/PokemonChampions/OpponentTeamReader.html",
        "Start on the team preview screen to read your opponent's team, and open the damage matrix of your team against it.",
        PanelQualityStanding::DEVELOPER,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


OpponentTeamReader::OpponentTeamReader()
    : DAMAGE_MATRIX_LINK("")
    , NOTIFICATION_OPPONENT_TEAM("Opponent Team", true, false, ImageAttachmentMode::PNG)
    , NOTIFICATIONS({
        &NOTIFICATION_OPPONENT_TEAM,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_OPTION(DAMAGE_MATRIX_LINK);
    PA_ADD_OPTION(NOTIFICATIONS);
}


void OpponentTeamReader::program(SingleSwitchProgramEnvironment& env, ProControllerContext&){
    DAMAGE_MATRIX_LINK.set_text("");

    VideoSnapshot screen = env.console.video().snapshot();
    std::array<std::string, TEAM_PREVIEW_SLOTS> team = read_opponent_team(env.console.logger(), screen);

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

    std::string summary;
    for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
        summary += std::format("{}. {}\n", slot + 1, champions_form_display_name(team[slot]));
    }
    env.console.log("Opponent team:\n" + summary, COLOR_BLUE);

    send_program_notification(
        env, NOTIFICATION_OPPONENT_TEAM,
        COLOR_BLUE,
        "Opponent Team",
        {{"Opponent Team", summary}},
        "",
        screen
    );

    std::string opponents;
    for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
        if (slot > 0){
            opponents += ",";
        }
        opponents += team[slot];
    }
    const std::string url = std::format("{}?opp={}", DAMAGE_MATRIX_URL, opponents);
    env.console.log("Damage matrix: " + url);
    DAMAGE_MATRIX_LINK.set_text(std::format("<a href=\"{}\"><b>Open the damage matrix</b></a> (in your browser)", url));
}



}
}
}
