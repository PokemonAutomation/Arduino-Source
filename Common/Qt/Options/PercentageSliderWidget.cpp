/*  Percentage Slider Widget
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>
#include <QSpinBox>
#include "PercentageSliderWidget.h"

namespace PokemonAutomation{

PercentageSliderWidget::PercentageSliderWidget(QWidget& parent, PercentageSliderOption& option)
    : QWidget(&parent)
    , ConfigWidget(option, *this)
    , m_option(option)
    , m_slider(new QSlider(Qt::Horizontal, this))
    , m_percent(new QSpinBox(this))
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* label = new QLabel(QString::fromStdString(option.label()), this);
    label->setWordWrap(true);
    label->setBuddy(m_slider);
    layout->addWidget(label, 1);

    auto* controls = new QHBoxLayout();
    layout->addLayout(controls, 1);
    m_slider->setRange(option.min_value(), option.max_value());
    m_slider->setTickInterval(10);
    m_slider->setTickPosition(QSlider::TicksBothSides);
    m_slider->setEnabled(option.lock_mode() != LockMode::READ_ONLY);
    controls->addWidget(m_slider, 1);
    m_percent->setRange(option.min_value(), option.max_value());
    m_percent->setSuffix("%");
    m_percent->setKeyboardTracking(false);
    m_percent->setReadOnly(option.lock_mode() == LockMode::READ_ONLY);
    controls->addWidget(m_percent);

    update_value();
    auto set_percent = [this](int percent){
        m_option.set(static_cast<uint8_t>(percent));
    };
    connect(m_slider, &QSlider::valueChanged, this, set_percent);
    connect(m_percent, &QSpinBox::valueChanged, this, set_percent);
}

void PercentageSliderWidget::update_value(){
    const QSignalBlocker block_slider(m_slider);
    const QSignalBlocker block_percent(m_percent);
    const int percent = m_option.current_value();
    m_slider->setValue(percent);
    m_percent->setValue(percent);
}

void PercentageSliderWidget::on_config_value_changed(void*){
    QMetaObject::invokeMethod(this, [this]{
        update_value();
    }, Qt::QueuedConnection);
}

}
