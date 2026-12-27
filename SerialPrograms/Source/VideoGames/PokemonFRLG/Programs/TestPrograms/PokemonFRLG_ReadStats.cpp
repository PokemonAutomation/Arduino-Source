/*  Read Stats
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <string>
#include "Common/Cpp/Color.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Inference/Pokemon_NameReader.h"
#include "VideoGames/PokemonFRLG/Inference/PokemonFRLG_StatsReader.h"
#include "PokemonFRLG_ReadStats.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace std::chrono_literals;


ReadStats_Descriptor::ReadStats_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonFRLG:ReadStats",
        Pokemon::STRING_POKEMON + " FRLG",
        "Read Summary Stats", "",
        "Read stats, level, name, and nature from the summary screen. Start "
        "on page 1 of summary.",
        PanelQualityStanding::DEVELOPER,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
){}

ReadStats::ReadStats()
    : LANGUAGE(
        "<b>Game Language:</b>",
        Pokemon::PokemonNameReader::instance().languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , PAGE(
        "<b>Summary Page:</b>",
        {
            { SummaryPage::first, "first", "first" },
            { SummaryPage::second, "second", "second" }
        },
        LockMode::LOCK_WHILE_RUNNING,
        SummaryPage::first
    )
{
    PA_ADD_OPTION(LANGUAGE);
    PA_ADD_OPTION(PAGE);
}

void ReadStats::program(
    SingleSwitchProgramEnvironment &env,
    CancellableScope &scope
){
    env.log_info(
        "Starting Read Stats program... Please ensure you are on Page 1 (POKEMON INFO)."
    );

    StatsReader reader;
    VideoOverlaySet overlays(env.console.overlay());
    reader.make_overlays(overlays);

    PokemonFRLG_Stats stats;

    if (PAGE == SummaryPage::first){
        env.log_info("Reading Page 1 (Name, Level, Nature)...");
        VideoSnapshot screen1 = env.console.video().snapshot();
        reader.read_page1(env.logger(), LANGUAGE, screen1, stats);

        std::string gender_strings[] = {"Male", "Female", "Genderless"};

        env.log_info("Name: " + stats.name);
        env.log_info("Level: " +
                (stats.level.has_value() ? std::to_string(*stats.level) : "???"));
        env.log_info("Nature: " + stats.nature);
        env.log_info("Gender: " + std::string(
            stats.gender.has_value() ? (
                (stats.gender == SummaryGender::Male) ? "Male" : (
                    (stats.gender == SummaryGender::Female) ? "Female" : "Genderless"
                )
            ) : "???"));
    }

    if (PAGE == SummaryPage::second){
        env.log_info("Reading Page 2 (Stats)...");
        VideoSnapshot screen2 = env.console.video().snapshot();
        reader.read_page2(env.logger(), LANGUAGE, screen2, stats);

        env.log_info("HP (Total): " + (stats.hp.has_value() ? std::to_string(*stats.hp) : "???"));
        env.log_info("Attack: " +
                (stats.attack.has_value() ? std::to_string(*stats.attack) : "???"));
        env.log_info("Defense: " +
                (stats.defense.has_value() ? std::to_string(*stats.defense) : "???"));
        env.log_info("Sp. Attack: " +
                (stats.sp_attack.has_value() ? std::to_string(*stats.sp_attack) : "???"));
        env.log_info("Sp. Defense: " +
                (stats.sp_defense.has_value() ? std::to_string(*stats.sp_defense) : "???"));
        env.log_info("Speed: " +
                (stats.speed.has_value() ? std::to_string(*stats.speed) : "???"));
    }

    env.log_info("Finished Reading Stats. Verification boxes are on overlay.",
                    COLOR_BLUE);
    scope.wait_for(10s);
}

} // namespace PokemonFRLG
} // namespace NintendoSwitch
} // namespace PokemonAutomation

