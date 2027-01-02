/*  Nintendo Switch 2 Joycon Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <set>
#include "Common/CRC32/pabb_CRC32.h"
#include "CommonFramework/Logging/Logger.h"
//#include "CommonFramework/PersistentSettings.h"
#ifdef QT_CORE_LIB
#include "CommonFramework/Panels/PanelTools.h"
#include "NintendoSwitch/NintendoSwitch_SettingsPanel.h"
#endif
#include "NintendoSwitch2_JoyconSettings.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{


//  The official Joy-Con 2 colors. Design formats 0x02 and 0x03 have the same
//  layout. The accent color differs between the two sides.
//  The Blue and Light Yellow Joy-Con 2s are missing here because their design
//  format and accent color are unknown.
struct NintendoSwitch2_JoyconColors{
    std::string name;
    uint8_t design_format;
    uint32_t body;
    uint32_t buttons;
    uint32_t stick_cap;
    uint32_t left_accent;
    uint32_t right_accent;

    void write_to_profile(NintendoSwitch2_JoyconProfile& profile, ControllerType controller) const{
        profile.official_name = name;
        profile.design_format = design_format;
        profile.body_color = body;
        profile.button_color = buttons;
        profile.stick_cap_color = stick_cap;
        switch (controller){
        case ControllerType::NintendoSwitch2_WiredLeftJoycon:
        case ControllerType::NintendoSwitch2_WirelessLeftJoycon:
            profile.accent_color = left_accent;
            break;
        case ControllerType::NintendoSwitch2_WiredRightJoycon:
        case ControllerType::NintendoSwitch2_WirelessRightJoycon:
            profile.accent_color = right_accent;
            break;
        default:;
        }
    }
};
const std::vector<NintendoSwitch2_JoyconColors>& NINTENDOSWITCH2_OFFICIAL_JOYCON_COLORS(){
    const static std::vector<NintendoSwitch2_JoyconColors> database{
        {"Joy-Con 2: Stock",                       0x02, 0x323232, 0xAAAAAA, 0x323232, 0x9BE1E6, 0xFF8C5F},
        {"Joy-Con 2: Light Purple / Light Green",  0x03, 0x323232, 0xAAAAAA, 0x323232, 0xE7B6F5, 0xA2F1BA},
    };
    return database;
}
const std::shared_ptr<const StringSelectDatabase>& NINTENDOSWITCH2_JOYCON_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> database = []{
        std::shared_ptr<StringSelectDatabase> db = std::make_shared<StringSelectDatabase>();
        db->add_entry(StringSelectEntry("Custom", "Custom"));
        for (const NintendoSwitch2_JoyconColors& item : NINTENDOSWITCH2_OFFICIAL_JOYCON_COLORS()){
            db->add_entry(StringSelectEntry(item.name, item.name));
        }
        return db;
    }();
    return database;
}

//  The names of the color schemes that are similar to the stock colors.
const std::set<std::string>& NINTENDOSWITCH2_STOCK_LIKE_JOYCON_COLORS(){
    static const std::set<std::string> database{
        "Joy-Con 2: Stock",
    };
    return database;
}

NintendoSwitch2_JoyconProfile NintendoSwitch2_JoyconSettingsTable::random_profile(
    ControllerType controller,
    const uint8_t* mac_address
){
    NintendoSwitch2_JoyconProfile profile{};

    uint32_t seed = 0;
    for (size_t c = 0; c < 100; c++, seed++){
        if (mac_address){
            pabb_crc32c_buffer(&seed, mac_address, 6 * sizeof(uint8_t));
        }else{
            uint64_t seed64 = std::chrono::high_resolution_clock::now().time_since_epoch().count();
            pabb_crc32c_buffer(&seed, &seed64, sizeof(seed64));
        }

        size_t index = seed % NINTENDOSWITCH2_OFFICIAL_JOYCON_COLORS().size();
        const NintendoSwitch2_JoyconColors& colors = NINTENDOSWITCH2_OFFICIAL_JOYCON_COLORS()[index];
        colors.write_to_profile(profile, controller);
        if (NINTENDOSWITCH2_STOCK_LIKE_JOYCON_COLORS().contains(colors.name)){
            continue;
        }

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
            profile.accent_color ^= 0xffffff;
        }
        break;
    }

    return profile;
}




NintendoSwitch2_JoyconSettingsRow::~NintendoSwitch2_JoyconSettingsRow(){
    randomize.remove_listener(static_cast<ButtonListener&>(*this));
    official_color.remove_listener(*this);
    stick_cap_color.remove_listener(*this);
    accent_color.remove_listener(*this);
    body_color.remove_listener(*this);
    button_color.remove_listener(*this);
}
NintendoSwitch2_JoyconSettingsRow::NintendoSwitch2_JoyconSettingsRow(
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
    , accent_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x9BE1E6, 0x9BE1E6
    )
    , stick_cap_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x323232, 0x323232
    )
    , official_color(
        NINTENDOSWITCH2_JOYCON_DATABASE(),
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
    add_option(accent_color, "Accent");
    add_option(stick_cap_color, "Stick Cap");
    add_option(randomize, "Randomize");
    add_option(official_color, "Official Color");

    if (random_profile){
        set_profile(NintendoSwitch2_JoyconSettingsTable::random_profile(controller, nullptr));
    }

    button_color.add_listener(*this);
    body_color.add_listener(*this);
    accent_color.add_listener(*this);
    stick_cap_color.add_listener(*this);
    official_color.add_listener(*this);
    randomize.add_listener(static_cast<ButtonListener&>(*this));
}
std::unique_ptr<EditableTableRow> NintendoSwitch2_JoyconSettingsRow::clone() const{
    std::unique_ptr<NintendoSwitch2_JoyconSettingsRow> ret(new NintendoSwitch2_JoyconSettingsRow(parent(), m_controller, false));
    ret->name.set((std::string)name);
    ret->controller_mac_address = controller_mac_address;
    ret->button_color.set(button_color);
    ret->body_color.set(body_color);
    ret->accent_color.set(accent_color);
    ret->stick_cap_color.set(stick_cap_color);
    ret->m_design_format = m_design_format;
    ret->official_color.set_by_index(official_color.index());
    return ret;
}
void NintendoSwitch2_JoyconSettingsRow::on_config_value_changed(void* object){
    if (
        object == &button_color ||
        object == &body_color ||
        object == &accent_color ||
        object == &stick_cap_color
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

        NintendoSwitch2_JoyconProfile profile{};
        NINTENDOSWITCH2_OFFICIAL_JOYCON_COLORS()[index - 1].write_to_profile(profile, m_controller);
        this->set_profile(profile);

        m_pending_official_load--;
    }catch (...){
        m_pending_official_load--;
        throw;
    }
}
void NintendoSwitch2_JoyconSettingsRow::on_press(ButtonCell& button){
    set_profile(NintendoSwitch2_JoyconSettingsTable::random_profile(m_controller, nullptr));
}




NintendoSwitch2_JoyconSettingsTable::NintendoSwitch2_JoyconSettingsTable(ControllerType controller)
    : EditableTableOption(
        controller == ControllerType::NintendoSwitch2_WirelessLeftJoycon
            ? "<b>NS2: Left Joycon:</b>"
            : "<b>NS2: Right Joycon:</b>",
        LockMode::UNLOCK_WHILE_RUNNING
    )
    , m_controller(controller)
{}
std::vector<std::string> NintendoSwitch2_JoyconSettingsTable::make_header() const{
    return std::vector<std::string>{
        "Name",
        "MAC Address",
        "Button",
        "Body",
        "Accent",
        "Stick Cap",
        "",
        "Quick Select",
    };
}
std::unique_ptr<EditableTableRow> NintendoSwitch2_JoyconSettingsTable::make_row(){
    return std::make_unique<NintendoSwitch2_JoyconSettingsRow>(*this, m_controller);
}
NintendoSwitch2_JoyconProfile NintendoSwitch2_JoyconSettingsTable::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
    NintendoSwitch2_JoyconProfile profile{};

    bool found = false;
    this->run_on_all_rows<NintendoSwitch2_JoyconSettingsRow>([&](const NintendoSwitch2_JoyconSettingsRow& row){
        if (row.controller_mac_address != mac_address){
            return false;
        }

        global_logger_tagged().log("NintendoSwitch2_JoyconSettingsTable: Found matching MAC address. Loading profile...");
        found = true;
        profile = row;
        return true;
    });

    if (found){
        return profile;
    }

    global_logger_tagged().log("NintendoSwitch2_JoyconSettingsTable: Creating new profile...");

    profile = random_profile(m_controller, mac_address);

    std::unique_ptr<NintendoSwitch2_JoyconSettingsRow> row(new NintendoSwitch2_JoyconSettingsRow(*this, m_controller, false));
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
