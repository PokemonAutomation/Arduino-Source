/*  Percentage Slider Widget
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PercentageSliderWidget_H
#define PokemonAutomation_PercentageSliderWidget_H

#include "Common/Cpp/Options/PercentageSliderOption.h"
#include "ConfigWidget.h"

class QSlider;
class QSpinBox;

namespace PokemonAutomation{

class PercentageSliderWidget : public QWidget, public ConfigWidget{
public:
    using ParentState = PercentageSliderOption;

    PercentageSliderWidget(QWidget& parent, PercentageSliderOption& option);
    virtual void update_value() override;

private:
    virtual void on_config_value_changed(void*) override;

    PercentageSliderOption& m_option;
    QSlider* m_slider;
    QSpinBox* m_percent;
};

}
#endif
