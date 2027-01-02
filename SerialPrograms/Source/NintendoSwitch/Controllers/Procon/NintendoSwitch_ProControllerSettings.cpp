/*  Nintendo Switch Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include "Common/CRC32/pabb_CRC32.h"
#include "CommonFramework/Logging/Logger.h"
//#include "CommonFramework/PersistentSettings.h"
#ifdef QT_CORE_LIB
#include "CommonFramework/Panels/PanelTools.h"
#include "NintendoSwitch/NintendoSwitch_SettingsPanel.h"
#endif
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerSettings.h"
#include "NintendoSwitch_ProControllerSettings.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{


ProconSettingsRow::~ProconSettingsRow(){
    randomize.remove_listener(static_cast<ButtonListener&>(*this));
    official_color.remove_listener(*this);
    right_grip.remove_listener(*this);
    left_grip.remove_listener(*this);
//    body_color.remove_listener(*this);
    button_color.remove_listener(*this);
}
ProconSettingsRow::ProconSettingsRow(EditableTableOption& parent_table, bool random_profile)
    : EditableTableRow(parent_table)
    , name(false, LockMode::UNLOCK_WHILE_RUNNING, "", "COM3")
    , controller_mac_address(LockMode::UNLOCK_WHILE_RUNNING, 6, nullptr)
    , button_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x0A1E19, 0x0A1E19
    )
    , body_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0xd0d0d0, 0xd0d0d0
    )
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
    , official_color(
        CONTROLLER_DATABASE(),
        LockMode::UNLOCK_WHILE_RUNNING,
        0
    )
    , randomize("Randomize")
    , m_pending_official_load(0)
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
        set_profile(ProconSettingsTable::random_profile(nullptr));
    }

    button_color.add_listener(*this);
//    body_color.add_listener(*this);
    left_grip.add_listener(*this);
    right_grip.add_listener(*this);
    official_color.add_listener(*this);
    randomize.add_listener(static_cast<ButtonListener&>(*this));
}
std::unique_ptr<EditableTableRow> ProconSettingsRow::clone() const{
    std::unique_ptr<ProconSettingsRow> ret(new ProconSettingsRow(parent(), false));
    ret->name.set((std::string)name);
    ret->controller_mac_address = controller_mac_address;
    ret->button_color.set(button_color);
    ret->body_color.set(body_color);
    ret->left_grip.set(left_grip);
    ret->right_grip.set(right_grip);
    ret->official_color.set_by_index(official_color.index());
    return ret;
}
void ProconSettingsRow::on_config_value_changed(void* object){
    if (object == &button_color ||
        object == &body_color ||
        object == &left_grip ||
        object == &right_grip
    ){
        if (m_pending_official_load.load(std::memory_order_relaxed) == 0){
            official_color.set_by_index(0);
        }
        return;
    }

    if (object != &official_color){
        return;
    }

    size_t index = official_color.index();
    if (index == 0){
        return;
    }

    try{
        m_pending_official_load++;

        ProControllerProfile profile{};
        OFFICIAL_CONTROLLER_COLORS()[index - 1]->write_to_profile(profile);
        this->set_profile(profile);

        m_pending_official_load--;
    }catch (...){
        m_pending_official_load--;
        throw;
    }
}
void ProconSettingsRow::on_press(ButtonCell& button){
    set_profile(ProconSettingsTable::random_profile(nullptr));
}




ProconSettingsTable::ProconSettingsTable()
    : EditableTableOption_t<ProconSettingsRow>(
        "<b>NS1: Pro Controller:</b>",
        LockMode::UNLOCK_WHILE_RUNNING
    )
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


static bool is_black(uint32_t x){
    uint8_t r = (uint8_t)(x >> 16);
    uint8_t g = (uint8_t)(x >>  8);
    uint8_t b = (uint8_t)(x >>  0);
    return r < 0x20 && g < 0x20 && b < 0x20;
}


ProControllerProfile ProconSettingsTable::random_profile(const uint8_t* mac_address){
    const std::vector<const ControllerColors*>& DATABASE = OFFICIAL_CONTROLLER_COLORS();

    ProControllerProfile profile{};

    uint32_t seed = 0;
    for (size_t c = 0; c < 100; c++, seed++){
        if (mac_address){
            pabb_crc32c_buffer(&seed, mac_address, 6 * sizeof(uint8_t));
        }else{
            uint64_t seed64 = std::chrono::high_resolution_clock::now().time_since_epoch().count();
            pabb_crc32c_buffer(&seed, &seed64, sizeof(seed64));
        }

        size_t index = seed % DATABASE.size();
//        cout << "index = " << index << ", seed = " << seed << ", size = " << DATABASE.size() << endl;

        DATABASE[index]->write_to_profile(profile);
        if (STOCK_LIKE_CONTROLLER_COLORS().contains(profile.official_name)){
            continue;
        }

//        cout << "name: " << profile.official_name << endl;

        //  Apply random shuffles.
        if (seed & 0x80000000){
            profile.official_name.clear();
            std::swap(profile.body_color, profile.button_color);
        }
        if (seed & 0x40000000){
            profile.official_name.clear();
            profile.body_color ^= 0xffffff;
        }
        if (seed & 0x20000000){
            profile.official_name.clear();
            profile.left_grip ^= 0xffffff;
        }
        if (seed & 0x10000000){
            profile.official_name.clear();
            profile.right_grip ^= 0xffffff;
        }

        //  Run blacklists.
        if (is_black(profile.left_grip)){
            continue;
        }
        if (is_black(profile.right_grip)){
            continue;
        }

        break;
    }

//    cout << tostr_hex(profile.body_color) << endl;
//    cout << tostr_hex(profile.left_grip) << endl;
//    cout << tostr_hex(profile.right_grip) << endl;

    return profile;
}
ProControllerProfile ProconSettingsTable::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
//    cout << "ProconSettingsTable::get_or_make_profile(): " << this << endl;

    ProControllerProfile profile{};

    bool found = false;
    this->run_on_all_rows([&](const ProconSettingsRow& row){
        if (row.controller_mac_address != mac_address){
            return false;
        }

        global_logger_tagged().log("ProconSettingsTable: Found matching MAC address. Loading profile...");
        found = true;
        profile = row;
        return true;
    });

    if (found){
        return profile;
    }

    global_logger_tagged().log("ProconSettingsTable: Creating new profile...");

    profile = random_profile(mac_address);

    std::unique_ptr<ProconSettingsRow> row(new ProconSettingsRow(*this, false));
    row->name.set(name);
    row->controller_mac_address.set(mac_address);
    row->set_profile(profile);

    this->append_row(std::move(row));
//    PERSISTENT_SETTINGS().write();

#ifdef QT_CORE_LIB
    //  This is brutal (tech-debt). The only way to force the settings to save
    //  is to load the panel. TODO: Redesign panels to allow external editing.
    //  This is also coming in from a different thread (not the main Qt thread).
    OptionsPanelWrapper<ConsoleSettingsPanel>().make_panel()->save_settings();
#endif

    return profile;
}


}
}
