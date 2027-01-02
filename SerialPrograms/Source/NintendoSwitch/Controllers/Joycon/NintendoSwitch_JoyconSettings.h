/*  Nintendo Switch Joycon Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_JoyconSettings_H
#define PokemonAutomation_NintendoSwitch_JoyconSettings_H

#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/ColorOption.h"
#include "Common/Cpp/Options/MacAddressOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "Controllers/ControllerTypes.h"

namespace PokemonAutomation{
namespace NintendoSwitch{



struct JoyconProfile{
    uint32_t button_color;
    uint32_t body_color;
    std::string official_name;
};

class JoyconSettingsRow
    : public EditableTableRow
    , public ConfigOption::Listener
    , private ButtonListener
{
public:
    ~JoyconSettingsRow();
    JoyconSettingsRow(
        EditableTableOption& parent_table,
        ControllerType controller,
        bool random_profile = true
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    operator JoyconProfile() const{
        return {
            button_color,
            body_color,
            official_color.slug(),
        };
    }
    void set_profile(const JoyconProfile& profile){
        button_color.set(profile.button_color);
        body_color.set(profile.body_color);
        official_color.set_by_slug(profile.official_name);
    }

private:
    virtual void on_config_value_changed(void* object) override;
    virtual void on_press(ButtonCell& button) override;

public:
    StringCell name;
    MacAddressCell controller_mac_address;
    ColorCell button_color;
    ColorCell body_color;
    StringSelectCell official_color;
    ButtonCell randomize;

private:
    const ControllerType m_controller;
    std::atomic<size_t> m_pending_official_load;
};


//  This is used for both the left and right joycons.
//  "controller" is the wireless controller type of that side.
class JoyconSettingsTable : public EditableTableOption{
public:
    JoyconSettingsTable(ControllerType controller);
    virtual std::vector<std::string> make_header() const override;
    virtual std::unique_ptr<EditableTableRow> make_row() override;

    static JoyconProfile random_profile(
        ControllerType controller,
        const uint8_t* mac_address
    );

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
