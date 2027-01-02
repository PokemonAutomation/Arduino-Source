/*  Nintendo Switch Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ProconSettings_H
#define PokemonAutomation_NintendoSwitch_ProconSettings_H

#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


struct ProControllerProfile{
    uint32_t button_color;
    uint32_t body_color;
    uint32_t left_grip;
    uint32_t right_grip;
    std::string official_name;
};


class ProconSettingsRow : public ControllerSettingsRow{
public:
    ~ProconSettingsRow();
    ProconSettingsRow(
        EditableTableOption& parent_table,
        bool random_profile = true
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    operator ProControllerProfile() const;
    void set_profile(const ProControllerProfile& profile);

private:
    virtual void load_official_colors(const ControllerColors& colors) override;
    virtual void on_config_value_changed(void* object) override;
    virtual void on_press(ButtonCell& button) override;

public:
    ColorCell left_grip;
    ColorCell right_grip;
};


class ProconSettingsTable : public ControllerSettingsTable{
public:
    ProconSettingsTable();
    virtual std::vector<std::string> make_header() const override;
    virtual std::unique_ptr<EditableTableRow> make_row() override;

    ProControllerProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );
};


}
}
#endif
