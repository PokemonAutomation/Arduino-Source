/*  Nintendo Switch Joycon Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_JoyconSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


static JoyconProfile make_random_profile(ControllerType controller, const uint8_t* mac_address){
    JoyconProfile profile{};

    uint32_t seed = 0;
    random_official_colors(seed, mac_address).write_to_profile(profile, controller);

    //  Apply random shuffles.
    if (seed & 0x80000000){
        profile.official_name.clear();
        std::swap(profile.body_color, profile.button_color);
    }
    if (seed & 0x40000000){
        profile.official_name.clear();
        profile.body_color = invert_RGB32(profile.body_color);
    }

    return profile;
}




JoyconSettingsRow::~JoyconSettingsRow(){
    remove_listeners();
}
JoyconSettingsRow::JoyconSettingsRow(
    EditableTableOption& parent_table,
    ControllerType controller,
    bool random_profile
)
    : ControllerSettingsRow(parent_table)
    , m_controller(controller)
{
    add_option(name, "Name");
    add_option(controller_mac_address, "Controller MAC Address");
    add_option(button_color, "Button");
    add_option(body_color, "Body");
    add_option(randomize, "Randomize");
    add_option(official_color, "Official Color");

    if (random_profile){
        set_profile(make_random_profile(controller, nullptr));
    }

    add_listeners();
}
std::unique_ptr<EditableTableRow> JoyconSettingsRow::clone() const{
    std::unique_ptr<JoyconSettingsRow> ret(new JoyconSettingsRow(parent(), m_controller, false));
    ret->copy_from(*this);
    return ret;
}
JoyconSettingsRow::operator JoyconProfile() const{
    return {
        button_color,
        body_color,
        official_color.slug(),
    };
}
void JoyconSettingsRow::set_profile(const JoyconProfile& profile){
    button_color.set(profile.button_color);
    body_color.set(profile.body_color);
    official_color.set_by_slug(profile.official_name);
}
void JoyconSettingsRow::load_official_colors(const ControllerColors& colors){
    JoyconProfile profile{};
    colors.write_to_profile(profile, m_controller);
    set_profile(profile);
}
void JoyconSettingsRow::on_press(ButtonCell& button){
    set_profile(make_random_profile(m_controller, nullptr));
}




JoyconSettingsTable::JoyconSettingsTable(ControllerType controller)
    : ControllerSettingsTable(
        std::string("<b>NS1: ") +
        (controller == ControllerType::NintendoSwitch_WirelessLeftJoycon ? "Left" : "Right") +
        " Joycon:</b>"
    )
    , m_controller(controller)
{}
std::vector<std::string> JoyconSettingsTable::make_header() const{
    return std::vector<std::string>{
        "Name",
        "MAC Address",
        "Button",
        "Body",
        "",
        "Quick Select",
    };
}
std::unique_ptr<EditableTableRow> JoyconSettingsTable::make_row(){
    return std::make_unique<JoyconSettingsRow>(*this, m_controller);
}
JoyconProfile JoyconSettingsTable::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
    std::shared_ptr<const ControllerSettingsRow> existing = find_row(mac_address);
    if (existing){
        return static_cast<const JoyconSettingsRow&>(*existing);
    }

    JoyconProfile profile = make_random_profile(m_controller, mac_address);

    std::unique_ptr<JoyconSettingsRow> row = std::make_unique<JoyconSettingsRow>(*this, m_controller, false);
    row->set_profile(profile);
    add_row(std::move(row), mac_address, name);

    return profile;
}


}
}
