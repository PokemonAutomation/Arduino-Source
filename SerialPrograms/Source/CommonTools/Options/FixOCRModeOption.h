/*  Fix OCR Mode Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_CommonTools_Options_FixOCRModeOption_H
#define PokemonAutomation_CommonTools_Options_FixOCRModeOption_H

#include "Common/Cpp/Options/EnumDropdownOption.h"

namespace PokemonAutomation{

enum class FixOCRMode{
    GENERATE_BASELINE,
    START_FRESH,
    INCREMENTAL,
};

class FixOCRModeOption : public EnumDropdownOption<FixOCRMode>{
public:
    FixOCRModeOption()
        : EnumDropdownOption<FixOCRMode>(
            "<b>Mode:</b>",
            {
                {FixOCRMode::GENERATE_BASELINE,   "baseline",     "Generate Baseline: Generate baseline data using display names."},
                {FixOCRMode::START_FRESH,         "start-fresh",  "Start Fresh: Use only baseline strings. Discard the misread spellings already in the dictionary."},
                {FixOCRMode::INCREMENTAL,         "incremental",  "Incremental: Keep the misread spellings already in the dictionary and add new ones."},
            },
            LockMode::LOCK_WHILE_RUNNING,
            FixOCRMode::GENERATE_BASELINE
        )
    {}
};



}
#endif
