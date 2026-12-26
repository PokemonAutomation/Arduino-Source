/*  Opponent Team Links
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include <string_view>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "PokemonChampions_OpponentTeamLinks.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonChampions{


constexpr std::string_view ROTOMLABS_URL = "https://rotomlabs.net/champions/damage-calculator/teams";


OpponentTeamLinks::OpponentTeamLinks()
    : BatchOption(LockMode::UNLOCK_WHILE_RUNNING)
    , ROTOMLABS_LINK("")
{
    PA_ADD_OPTION(ROTOMLABS_LINK);
}

void OpponentTeamLinks::clear(){
    ROTOMLABS_LINK.set_text("");
}

void OpponentTeamLinks::show_and_send(
    ProgramEnvironment& env, Logger& logger, EventNotificationOption& notification,
    BattleFormat format, const std::array<std::string, TEAM_PREVIEW_SLOTS>& team,
    const ImageViewRGB32& screen
){
    std::string summary;
    std::string opponents;
    for (size_t slot = 0; slot < TEAM_PREVIEW_SLOTS; slot++){
        summary += std::format("{}. {}\n", slot + 1, champions_form_display_name(team[slot]));
        if (slot > 0){
            opponents += ",";
        }
        opponents += team[slot];
    }
    logger.log("Opponent team:\n" + summary, COLOR_BLUE);

    const std::string format_slug = battle_format_slug(format);
    const std::string rotomlabs_url = std::format("{}?opp={}&format={}", ROTOMLABS_URL, opponents, format_slug);
    logger.log("RotomLabs: " + rotomlabs_url);
    ROTOMLABS_LINK.set_text(std::format(
        "<a href=\"{}\"><b>Open RotomLabs</b></a> (in your browser)",
        rotomlabs_url
    ));

    send_program_notification(
        env, notification,
        COLOR_BLUE,
        "Opponent Team",
        {
            {"Format", battle_format_name(format)},
            {"Opponent Team", summary},
            {"RotomLabs", std::format("[Open RotomLabs]({})", rotomlabs_url)},
        },
        "",
        screen
    );
}



}
}
}
