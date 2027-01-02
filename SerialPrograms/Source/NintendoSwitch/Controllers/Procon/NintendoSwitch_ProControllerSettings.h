/*  Nintendo Switch Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ProControllerSettings_H
#define PokemonAutomation_NintendoSwitch_ProControllerSettings_H

#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/ColorOption.h"
#include "Common/Cpp/Options/MacAddressOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "CommonTools/Options/StringSelectOption.h"

namespace PokemonAutomation{
namespace NintendoSwitch{



struct ProControllerProfile{
    uint32_t button_color;
    uint32_t body_color;
    uint32_t left_grip;
    uint32_t right_grip;
    std::string official_name;
};

class ProconSettingsRow
    : public EditableTableRow
    , public ConfigOption::Listener
    , private ButtonListener
{
public:
    ~ProconSettingsRow();
    ProconSettingsRow(EditableTableOption& parent_table, bool random_profile = true);
    virtual std::unique_ptr<EditableTableRow> clone() const override;

    operator ProControllerProfile() const{
        return {
            button_color,
            body_color,
            left_grip,
            right_grip,
            official_color.slug(),
        };
    }
    void set_profile(const ProControllerProfile& profile){
        button_color.set(profile.button_color);
        body_color.set(profile.body_color);
        left_grip.set(profile.left_grip);
        right_grip.set(profile.right_grip);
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
    ColorCell left_grip;
    ColorCell right_grip;
    StringSelectCell official_color;
    ButtonCell randomize;

private:
    std::atomic<size_t> m_pending_official_load;
};


class ProconSettingsTable : public EditableTableOption_t<ProconSettingsRow>{
public:
    ProconSettingsTable();
    virtual std::vector<std::string> make_header() const override;

    static ProControllerProfile random_profile(const uint8_t* mac_address);

    ProControllerProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );
};


}
}
#endif
