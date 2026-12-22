/*  BDSP RNG Options
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <utility>
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SummaryReader.h"
#include "PokemonBDSP/Rng/PokemonBDSP_RngDatabases.h"
#include "PokemonBDSP_RngOptions.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


RngLanguageOption::RngLanguageOption()
    : LanguageOCROption(
        "<b>Game Language:</b>",
        summary_nature_languages(),
        LockMode::LOCK_WHILE_RUNNING, true
    )
{}


RngSynchronizeOption::RngSynchronizeOption()
    : BooleanCheckBoxOption(
        "<b>Synchronize:</b>",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
{}

RngSynchronizeNatureOption::RngSynchronizeNatureOption()
    : IntegerEnumDropdownOption(
        "<b>Synchronize nature:</b>",
        bdsp_nature_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
{}

BdspLead RngSynchronizeNatureOption::lead(bool synchronize) const{
    BdspLead ret;
    if (synchronize){
        ret.kind = BdspLeadKind::Synchronize;
        ret.synchronize_nature = (uint8_t)current_value();
    }
    return ret;
}


RngStopConditionsOption::RngStopConditionsOption()
    : RngStopConditionsOption(
        "Stop if the " + STRING_POKEMON + " matches any of these filters.<br>",
        false
    )
{}
RngStopConditionsOption::RngStopConditionsOption(const std::string& description, bool allow_hidden_ability)
    : BdspRngFilterTable(
        "<b>Stop Conditions:</b><br>" + description,
        StatsHuntMiscFeatureFlags{
            /*action*/ false, /*shiny*/ true, /*gender*/ true, /*nature*/ true
        },
        allow_hidden_ability
    )
{}


RngEyeBoxOption::RngEyeBoxOption(std::string label)
    : BoxOption(
        std::move(label),
        LockMode::LOCK_WHILE_RUNNING,
        BoxOption::EnableMode::ALWAYS_ENABLED,
        false,
        {0.475, 0.440, 0.025, 0.045},
        false       //  Most users draw the box instead.
    )
{
    //  Only useful to developers. Text that is not a box would reset the eye box to zeros.
    BOX_COORDINATES.set_visibility(ConfigOptionState::HIDDEN);
}

RngDrawEyeBoxOption::RngDrawEyeBoxOption(const std::string& label, const std::string& description)
    : BooleanCheckBoxOption(
        "<b>" + label + "</b>" + (description.empty() ? "" : "<br>" + description),
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
{}


RngHumanoidsOption::RngHumanoidsOption()
    : SimpleIntegerOption<uint8_t>(
        "<b>Characters that blink:</b><br>"
        "Include the player and anyone off screen.<br>Set this to zero to detect automatically.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 100
    )
{}


RngAdvancesCorrectionOption::RngAdvancesCorrectionOption(
    int8_t min_value, int8_t max_value, const std::string& note
)
    : SimpleIntegerOption<int8_t>(
        "<b>Advances Correction:</b><br>"
        "Raise this if attempts are late, and lower it if they are early."
        + (note.empty() ? "" : " " + note),
        LockMode::LOCK_WHILE_RUNNING,
        0, min_value, max_value
    )
{}

RngAutoCorrectOption::RngAutoCorrectOption()
    : BooleanCheckBoxOption(
        "<b>Correct automatically:</b><br>"
        "Adjust the correction when several attempts in a row are early or late.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
{}


RngBallSelectOption::RngBallSelectOption(const std::string& default_slug)
    : PokemonBallSelectOption(
        "<b>Ball to catch with:</b><br>"
        "Non-shiny " + STRING_POKEMON + " are caught to read their stats.<br>Resetting restores the ball, so it isn't used up.",
        LockMode::LOCK_WHILE_RUNNING,
        default_slug
    )
{}


RngMaxResetsOption::RngMaxResetsOption(const std::string& label)
    : SimpleIntegerOption<uint16_t>(
        "<b>" + label + "</b><br>"
        "Set this to zero for no limit.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 1000
    )
{}


RngDexSearchAdvancesOption::RngDexSearchAdvancesOption()
    : SimpleIntegerOption<uint32_t>(
        "<b>Maximum target advances:</b><br>"
        "Far away targets are reached by scrolling the " + STRING_POKEDEX + ".",
        LockMode::UNLOCK_WHILE_RUNNING,
        1000000, 1000, 100000000
    )
{}


RngTakeVideoOption::RngTakeVideoOption()
    : BooleanCheckBoxOption(
        "<b>Take Video:</b><br>"
        "Record a video when a shiny is found.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
{}


RngNotificationOption::RngNotificationOption(std::string label)
    : EventNotificationOption(
        std::move(label),
        true, true, ImageAttachmentMode::JPG,
        {"Notifs", "Showcase"}
    )
{}


}
}
}
