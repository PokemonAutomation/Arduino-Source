/*  Nintendo Switch Joycon Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_JoyconSettings_H
#define PokemonAutomation_NintendoSwitch_JoyconSettings_H

#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


struct JoyconProfile{
    uint32_t button_color;
    uint32_t body_color;
    std::string official_name;
};


class JoyconSettingsRow : public ControllerSettingsRow{
public:
    ~JoyconSettingsRow();
    JoyconSettingsRow(
        EditableTableOption& parent_table,
        ControllerType controller,
        bool random_profile = true
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    operator JoyconProfile() const;
    void set_profile(const JoyconProfile& profile);

private:
    virtual void load_official_colors(const ControllerColors& colors) override;
    virtual void on_press(ButtonCell& button) override;

private:
    const ControllerType m_controller;
};


//  This is used for both the left and right joycons.
//  "controller" is the wireless controller type of that side.
class JoyconSettingsTable : public ControllerSettingsTable{
public:
    JoyconSettingsTable(ControllerType controller);
    virtual std::vector<std::string> make_header() const override;
    virtual std::unique_ptr<EditableTableRow> make_row() override;

    JoyconProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );

private:
    const ControllerType m_controller;
};


}
}
#endif
