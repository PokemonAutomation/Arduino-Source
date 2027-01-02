/*  Nintendo Switch Joycon Settings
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
#include "NintendoSwitch_JoyconSettings.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{


JoyconSettingsRow::~JoyconSettingsRow(){
    randomize.remove_listener(static_cast<ButtonListener&>(*this));
    official_color.remove_listener(*this);
//    body_color.remove_listener(*this);
    button_color.remove_listener(*this);
}
JoyconSettingsRow::JoyconSettingsRow(
    EditableTableOption& parent_table,
    ControllerType controller,
    bool random_profile
)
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
    , official_color(
        CONTROLLER_DATABASE(),
        LockMode::UNLOCK_WHILE_RUNNING,
        0
    )
    , randomize("Randomize")
    , m_controller(controller)
    , m_pending_official_load(0)
{
    add_option(name, "Name");
    add_option(controller_mac_address, "Controller MAC Address");
    add_option(button_color, "Button");
    add_option(body_color, "Body");
    add_option(randomize, "Randomize");
    add_option(official_color, "Official Color");

    if (random_profile){
        set_profile(JoyconSettingsTable::random_profile(controller, nullptr));
    }

    button_color.add_listener(*this);
//    body_color.add_listener(*this);
    official_color.add_listener(*this);
    randomize.add_listener(static_cast<ButtonListener&>(*this));
}
std::unique_ptr<EditableTableRow> JoyconSettingsRow::clone() const{
    std::unique_ptr<JoyconSettingsRow> ret(new JoyconSettingsRow(parent(), m_controller, false));
    ret->name.set((std::string)name);
    ret->controller_mac_address = controller_mac_address;
    ret->button_color.set(button_color);
    ret->body_color.set(body_color);
    ret->official_color.set_by_index(official_color.index());
    return ret;
}
void JoyconSettingsRow::on_config_value_changed(void* object){
    if (object == &button_color
//        || object == &body_color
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

        JoyconProfile profile{};
        OFFICIAL_CONTROLLER_COLORS()[index - 1]->write_to_profile(profile, m_controller);
        this->set_profile(profile);

        m_pending_official_load--;
    }catch (...){
        m_pending_official_load--;
        throw;
    }
}
void JoyconSettingsRow::on_press(ButtonCell& button){
    set_profile(JoyconSettingsTable::random_profile(m_controller, nullptr));
}




JoyconSettingsTable::JoyconSettingsTable(ControllerType controller)
    : EditableTableOption(
        controller == ControllerType::NintendoSwitch_WirelessLeftJoycon
            ? "<b>NS1: Left Joycon:</b>"
            : "<b>NS1: Right Joycon:</b>",
        LockMode::UNLOCK_WHILE_RUNNING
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


JoyconProfile JoyconSettingsTable::random_profile(
    ControllerType controller,
    const uint8_t* mac_address
){
    const std::vector<const ControllerColors*>& DATABASE = OFFICIAL_CONTROLLER_COLORS();

    JoyconProfile profile{};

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

        DATABASE[index]->write_to_profile(profile, controller);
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
        break;
    }

//    cout << tostr_hex(profile.body_color) << endl;

    return profile;
}
JoyconProfile JoyconSettingsTable::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
//    cout << "JoyconSettingsTable::get_or_make_profile(): " << this << endl;

    JoyconProfile profile{};

    bool found = false;
    this->run_on_all_rows<JoyconSettingsRow>([&](const JoyconSettingsRow& row){
        if (row.controller_mac_address != mac_address){
            return false;
        }

        global_logger_tagged().log("JoyconSettingsTable: Found matching MAC address. Loading profile...");
        found = true;
        profile = row;
        return true;
    });

    if (found){
        return profile;
    }

    global_logger_tagged().log("JoyconSettingsTable: Creating new profile...");

    profile = random_profile(m_controller, mac_address);

    std::unique_ptr<JoyconSettingsRow> row(new JoyconSettingsRow(*this, m_controller, false));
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
