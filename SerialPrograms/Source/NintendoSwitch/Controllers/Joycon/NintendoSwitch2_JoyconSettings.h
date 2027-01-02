/*  Nintendo Switch 2 Joycon Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch2_JoyconSettings_H
#define PokemonAutomation_NintendoSwitch2_JoyconSettings_H

#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/ColorOption.h"
#include "Common/Cpp/Options/MacAddressOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "Controllers/ControllerTypes.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


//  The colors of the Joy-Con 2 design block that the controller flash serves
//  to the console. The design formats share their first four segments:
//    0x02, 0x03: body, buttons, accent, stick cap
//    0x05:       body, buttons, stick skirt, stick cap, rail insert
//  The accent and stick skirt share the same slot. The segments that a format
//  doesn't use are ignored when writing.
struct NintendoSwitch2_JoyconProfile{
    uint32_t button_color;
    uint32_t body_color;
    uint32_t accent_color;
    uint32_t stick_cap_color;
    uint32_t rail_insert_color;
    //  0x02, 0x03 or 0x05.
    uint8_t design_format;
    std::string official_name;
};

class NintendoSwitch2_JoyconSettingsRow
    : public EditableTableRow
    , public ConfigOption::Listener
    , private ButtonListener
{
public:
    ~NintendoSwitch2_JoyconSettingsRow();
    NintendoSwitch2_JoyconSettingsRow(
        EditableTableOption& parent_table,
        ControllerType controller,
        bool random_profile = true
    );
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    operator NintendoSwitch2_JoyconProfile() const{
        return {
            button_color,
            body_color,
            accent_color,
            stick_cap_color,
            rail_insert_color,
            design_format(),
            official_color.slug(),
        };
    }
    void set_profile(const NintendoSwitch2_JoyconProfile& profile){
        button_color.set(profile.button_color);
        body_color.set(profile.body_color);
        accent_color.set(profile.accent_color);
        stick_cap_color.set(profile.stick_cap_color);
        rail_insert_color.set(profile.rail_insert_color);
        set_design_format(profile.design_format);
        official_color.set_by_slug(profile.official_name);
    }

private:
    uint8_t design_format() const;
    void set_design_format(uint8_t format);

    virtual void on_config_value_changed(void* object) override;
    virtual void on_press(ButtonCell& button) override;

public:
    StringCell name;
    MacAddressCell controller_mac_address;
    ColorCell button_color;
    ColorCell body_color;
    ColorCell accent_color;
    ColorCell stick_cap_color;
    ColorCell rail_insert_color;
    StringSelectCell design;
    StringSelectCell official_color;
    ButtonCell randomize;

private:
    const ControllerType m_controller;
    std::atomic<size_t> m_pending_official_load;
};


//  This is used for both the left and right joycons.
//  "controller" is the wireless controller type of that side.
class NintendoSwitch2_JoyconSettingsTable : public EditableTableOption{
public:
    NintendoSwitch2_JoyconSettingsTable(ControllerType controller);
    virtual std::vector<std::string> make_header() const override;
    virtual std::unique_ptr<EditableTableRow> make_row() override;

    static NintendoSwitch2_JoyconProfile random_profile(
        ControllerType controller,
        const uint8_t* mac_address
    );

    NintendoSwitch2_JoyconProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );

private:
    const ControllerType m_controller;
};


}
}
#endif
