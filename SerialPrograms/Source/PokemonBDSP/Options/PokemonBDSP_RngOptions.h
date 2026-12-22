/*  BDSP RNG Options
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Options that the RNG programs share.
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_RngOptions_H
#define PokemonAutomation_PokemonBDSP_RngOptions_H

#include <stdint.h>
#include <string>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "CommonFramework/Notifications/EventNotificationOption.h"
#include "CommonFramework/Options/BoxOption.h"
#include "CommonTools/Options/LanguageOCROption.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "PokemonBDSP_RngFilter.h"
#include "VideoGames/PokemonSwSh/Options/PokemonSwSh_BallSelectOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The game language, for reading the summary.
class RngLanguageOption : public OCR::LanguageOCROption{
public:
    RngLanguageOption();
};


//  Whether the lead has Synchronize.
class RngSynchronizeOption : public BooleanCheckBoxOption{
public:
    RngSynchronizeOption();
};

class RngSynchronizeNatureOption : public IntegerEnumDropdownOption{
public:
    RngSynchronizeNatureOption();

    //  The lead with this nature if "synchronize" is set. Otherwise, a lead with no effect.
    Pokemon::BdspLead lead(bool synchronize) const;
};


class RngStopConditionsOption : public BdspRngFilterTable{
public:
    RngStopConditionsOption();
    RngStopConditionsOption(const std::string& description, bool allow_hidden_ability);
};


class RngEyeBoxOption : public BoxOption{
public:
    RngEyeBoxOption(std::string label = "Eye Box");
};

class RngDrawEyeBoxOption : public BooleanCheckBoxOption{
public:
    //  "description" goes below the label, if not empty.
    RngDrawEyeBoxOption(
        const std::string& label = "Draw the eye box at the start:",
        const std::string& description = ""
    );
};


//  How many characters blink.
class RngHumanoidsOption : public SimpleIntegerOption<uint8_t>{
public:
    RngHumanoidsOption();
};


class RngAdvancesCorrectionOption : public SimpleIntegerOption<int8_t>{
public:
    //  "note" is added to the end of the description.
    RngAdvancesCorrectionOption(int8_t min_value, int8_t max_value, const std::string& note = "");
};

class RngAutoCorrectOption : public BooleanCheckBoxOption{
public:
    RngAutoCorrectOption();
};


//  The ball that catches a Pokemon so its stats can be read.
class RngBallSelectOption : public PokemonSwSh::PokemonBallSelectOption{
public:
    RngBallSelectOption(const std::string& default_slug);
};


class RngMaxResetsOption : public SimpleIntegerOption<uint16_t>{
public:
    RngMaxResetsOption(const std::string& label = "Maximum resets:");
};


class RngDexSearchAdvancesOption : public SimpleIntegerOption<uint32_t>{
public:
    RngDexSearchAdvancesOption();
    RngDexSearchAdvancesOption(const std::string& description, uint32_t min_value);
};


class RngTakeVideoOption : public BooleanCheckBoxOption{
public:
    RngTakeVideoOption();
};


//  For a hit or a shiny.
class RngNotificationOption : public EventNotificationOption{
public:
    RngNotificationOption(std::string label);
};


}
}
}
#endif
