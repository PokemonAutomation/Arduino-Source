/*  Percentage Slider Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PercentageSliderOption_H
#define PokemonAutomation_PercentageSliderOption_H

#include "SimpleIntegerOption.h"

namespace PokemonAutomation{

class PercentageSliderOption : public UiState<PercentageSliderOption, SimpleIntegerOption<uint8_t>>{
public:
    PercentageSliderOption(std::string label, LockMode lock_mode, uint8_t default_value)
        : UiState(std::move(label), lock_mode, default_value, 0, 100)
    {}
};

}
#endif
