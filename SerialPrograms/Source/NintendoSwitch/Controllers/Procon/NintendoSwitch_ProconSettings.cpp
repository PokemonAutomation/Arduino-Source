/*  Nintendo Switch Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "NintendoSwitch_ProconSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


static bool is_black(uint32_t x){
    uint8_t r = (uint8_t)(x >> 16);
    uint8_t g = (uint8_t)(x >>  8);
    uint8_t b = (uint8_t)(x >>  0);
    return r < 0x20 && g < 0x20 && b < 0x20;
}

static ProControllerProfile make_random_profile(const uint8_t* mac_address){
    ProControllerProfile profile{};

    uint32_t seed = 0;
    for (size_t c = 0; c < 100; c++, seed++){
        random_official_colors(seed, mac_address).write_to_profile(profile);

        //  Apply random shuffles.
        if (seed & 0x80000000){
            profile.official_name.clear();
            std::swap(profile.body_color, profile.button_color);
        }
        if (seed & 0x40000000){
            profile.official_name.clear();
            profile.body_color = invert_RGB32(profile.body_color);
        }
        if (seed & 0x20000000){
            profile.official_name.clear();
            profile.left_grip = invert_RGB32(profile.left_grip);
        }
        if (seed & 0x10000000){
            profile.official_name.clear();
            profile.right_grip = invert_RGB32(profile.right_grip);
        }

        if (!is_black(profile.left_grip) && !is_black(profile.right_grip)){
            break;
        }
    }

    return profile;
}




ProconSettingsRow::~ProconSettingsRow(){
    left_grip.remove_listener(*this);
    right_grip.remove_listener(*this);
    remove_listeners();
}
ProconSettingsRow::ProconSettingsRow(
    EditableTableOption& parent_table,
    bool random_profile
)
    : ControllerSettingsRow(parent_table)
    , left_grip(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x82FF96, 0x82FF96
    )
    , right_grip(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x96F5F5, 0x96F5F5
    )
{
    add_option(name, "Name");
    add_option(controller_mac_address, "Controller MAC Address");
    add_option(button_color, "Button");
    add_option(body_color, "Body");
    add_option(left_grip, "Left Grip");
    add_option(right_grip, "Right Grip");
    add_option(randomize, "Randomize");
    add_option(official_color, "Official Color");

    if (random_profile){
        set_profile(make_random_profile(nullptr));
    }

    add_listeners();
    left_grip.add_listener(*this);
    right_grip.add_listener(*this);
}
std::unique_ptr<EditableTableRow> ProconSettingsRow::clone() const{
    std::unique_ptr<ProconSettingsRow> ret(new ProconSettingsRow(parent(), false));
    ret->left_grip.set(left_grip);
    ret->right_grip.set(right_grip);
    ret->copy_from(*this);
    return ret;
}
ProconSettingsRow::operator ProControllerProfile() const{
    return {
        button_color,
        body_color,
        left_grip,
        right_grip,
        official_color.slug(),
    };
}
void ProconSettingsRow::set_profile(const ProControllerProfile& profile){
    button_color.set(profile.button_color);
    body_color.set(profile.body_color);
    left_grip.set(profile.left_grip);
    right_grip.set(profile.right_grip);
    official_color.set_by_slug(profile.official_name);
}
void ProconSettingsRow::load_official_colors(const ControllerColors& colors){
    ProControllerProfile profile{};
    colors.write_to_profile(profile);
    set_profile(profile);
}
void ProconSettingsRow::on_config_value_changed(void* object){
    if (object == &left_grip || object == &right_grip){
        set_to_custom();
        return;
    }
    ControllerSettingsRow::on_config_value_changed(object);
}
void ProconSettingsRow::on_press(ButtonCell& button){
    set_profile(make_random_profile(nullptr));
}




ProconSettingsTable::ProconSettingsTable()
    : ControllerSettingsTable("<b>NS1: Pro Controller:</b>")
{}
std::vector<std::string> ProconSettingsTable::make_header() const{
    return std::vector<std::string>{
        "Name",
        "MAC Address",
        "Button",
        "Body",
        "Left Grip",
        "Right Grip",
        "",
        "Quick Select",
    };
}
std::unique_ptr<EditableTableRow> ProconSettingsTable::make_row(){
    return std::make_unique<ProconSettingsRow>(*this);
}
ProControllerProfile ProconSettingsTable::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
    std::shared_ptr<const ControllerSettingsRow> existing = find_row(mac_address);
    if (existing){
        return static_cast<const ProconSettingsRow&>(*existing);
    }

    ProControllerProfile profile = make_random_profile(mac_address);

    std::unique_ptr<ProconSettingsRow> row = std::make_unique<ProconSettingsRow>(*this, false);
    row->set_profile(profile);
    add_row(std::move(row), mac_address, name);

    return profile;
}


}
}
