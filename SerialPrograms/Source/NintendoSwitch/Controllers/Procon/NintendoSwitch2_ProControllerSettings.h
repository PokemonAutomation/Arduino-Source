/*  Nintendo Switch 2 Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch2_ProControllerSettings_H
#define PokemonAutomation_NintendoSwitch2_ProControllerSettings_H

#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/ColorOption.h"
#include "Common/Cpp/Options/MacAddressOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "CommonTools/Options/StringSelectOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


//  The colors of the Pro Controller 2 design block that the controller flash
//  serves to the console. The two design formats share their first four
//  segments, and format 0x04 adds the triggers, stick caps and stick skirts:
//    0x01: body, buttons, accent, grip
//    0x04: body, buttons, backplate, grip, left trigger, right trigger,
//          stick caps, left stick skirt, right stick skirt
//  The segments that a format doesn't use are ignored when writing.
struct NintendoSwitch2_ProControllerProfile{
    uint32_t button_color;
    uint32_t body_color;
    uint32_t accent_color;
    uint32_t grip_color;
    uint32_t left_trigger_color;
    uint32_t right_trigger_color;
    uint32_t stick_cap_color;
    uint32_t left_stick_skirt_color;
    uint32_t right_stick_skirt_color;
    //  0x01 or 0x04.
    uint8_t design_format;
    std::string official_name;
};

class NintendoSwitch2_ProconSettingsRow
    : public EditableTableRow
    , public ConfigOption::Listener
    , private ButtonListener
{
public:
    ~NintendoSwitch2_ProconSettingsRow();
    NintendoSwitch2_ProconSettingsRow(EditableTableOption& parent_table, bool random_profile = true);
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    operator NintendoSwitch2_ProControllerProfile() const{
        return {
            button_color,
            body_color,
            accent_color,
            grip_color,
            left_trigger_color,
            right_trigger_color,
            stick_cap_color,
            left_stick_skirt_color,
            right_stick_skirt_color,
            design_format(),
            official_color.slug(),
        };
    }
    void set_profile(const NintendoSwitch2_ProControllerProfile& profile){
        button_color.set(profile.button_color);
        body_color.set(profile.body_color);
        accent_color.set(profile.accent_color);
        grip_color.set(profile.grip_color);
        left_trigger_color.set(profile.left_trigger_color);
        right_trigger_color.set(profile.right_trigger_color);
        stick_cap_color.set(profile.stick_cap_color);
        left_stick_skirt_color.set(profile.left_stick_skirt_color);
        right_stick_skirt_color.set(profile.right_stick_skirt_color);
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
    ColorCell grip_color;
    ColorCell left_trigger_color;
    ColorCell right_trigger_color;
    ColorCell stick_cap_color;
    ColorCell left_stick_skirt_color;
    ColorCell right_stick_skirt_color;
    StringSelectCell design;
    StringSelectCell official_color;
    ButtonCell randomize;

private:
    std::atomic<size_t> m_pending_official_load;
};


class NintendoSwitch2_ProconSettingsTable : public EditableTableOption_t<NintendoSwitch2_ProconSettingsRow>{
public:
    NintendoSwitch2_ProconSettingsTable();
    virtual std::vector<std::string> make_header() const override;

    static NintendoSwitch2_ProControllerProfile random_profile(const uint8_t* mac_address);

    NintendoSwitch2_ProControllerProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );
};


}
}
#endif
