/*  Nintendo Switch 2 Pro Controller Settings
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
#include "NintendoSwitch2_ProControllerSettings.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{


//  The design formats this table supports, in the same order as the "Design"
//  dropdown.
const std::vector<uint8_t>& NINTENDOSWITCH2_PROCON_DESIGNS(){
    static const std::vector<uint8_t> designs{
        0x01,    //  Standard
        0x04,    //  TLoZ 40th Anniversary Edition
    };
    return designs;
}
const std::shared_ptr<const StringSelectDatabase>& NINTENDOSWITCH2_PROCON_DESIGN_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> database = []{
        std::shared_ptr<StringSelectDatabase> db = std::make_shared<StringSelectDatabase>();
        db->add_entry(StringSelectEntry("Standard", "Standard"));
        db->add_entry(StringSelectEntry("TLoZ 40th Anniversary Edition", "TLoZ 40th Anniversary Edition"));
        return db;
    }();
    return database;
}


//  The official Pro Controller 2 colors. The colors that format 0x01 doesn't
//  use are zero.
struct NintendoSwitch2_ProconColors{
    std::string name;
    uint8_t design_format;
    uint32_t body;
    uint32_t buttons;
    uint32_t accent;
    uint32_t grip;
    uint32_t left_trigger;
    uint32_t right_trigger;
    uint32_t stick_caps;
    uint32_t left_stick_skirt;
    uint32_t right_stick_skirt;

    void write_to_profile(NintendoSwitch2_ProControllerProfile& profile) const{
        profile.official_name = name;
        profile.design_format = design_format;
        profile.body_color = body;
        profile.button_color = buttons;
        profile.accent_color = accent;
        profile.grip_color = grip;
        profile.left_trigger_color = left_trigger;
        profile.right_trigger_color = right_trigger;
        profile.stick_cap_color = stick_caps;
        profile.left_stick_skirt_color = left_stick_skirt;
        profile.right_stick_skirt_color = right_stick_skirt;
    }
};
const std::vector<NintendoSwitch2_ProconColors>& NINTENDOSWITCH2_OFFICIAL_PROCON_COLORS(){
    const static std::vector<NintendoSwitch2_ProconColors> database{
        {"Pro Controller 2: Stock Black",                0x01, 0x232323, 0xA0A0A0, 0xE6E6E6, 0x323232, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000},
        {"Pro Controller 2: TLoZ 40th Anniversary",      0x04, 0x232323, 0xA0A0A0, 0xCDB941, 0x3C644B, 0xCDB941, 0xCDB941, 0x282828, 0x286E4B, 0xCDB941},
    };
    return database;
}
const std::shared_ptr<const StringSelectDatabase>& NINTENDOSWITCH2_PROCON_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> database = []{
        std::shared_ptr<StringSelectDatabase> db = std::make_shared<StringSelectDatabase>();
        db->add_entry(StringSelectEntry("Custom", "Custom"));
        for (const NintendoSwitch2_ProconColors& item : NINTENDOSWITCH2_OFFICIAL_PROCON_COLORS()){
            db->add_entry(StringSelectEntry(item.name, item.name));
        }
        return db;
    }();
    return database;
}

//  The names of the color schemes that are similar to the stock colors.
const std::set<std::string>& NINTENDOSWITCH2_STOCK_LIKE_PROCON_COLORS(){
    static const std::set<std::string> database{
        "Pro Controller 2: Stock Black",
    };
    return database;
}

NintendoSwitch2_ProControllerProfile NintendoSwitch2_ProconSettingsTable::random_profile(const uint8_t* mac_address){
    NintendoSwitch2_ProControllerProfile profile{};

    uint32_t seed = 0;
    for (size_t c = 0; c < 100; c++, seed++){
        if (mac_address){
            pabb_crc32c_buffer(&seed, mac_address, 6 * sizeof(uint8_t));
        }else{
            uint64_t seed64 = std::chrono::high_resolution_clock::now().time_since_epoch().count();
            pabb_crc32c_buffer(&seed, &seed64, sizeof(seed64));
        }

        size_t index = seed % NINTENDOSWITCH2_OFFICIAL_PROCON_COLORS().size();
        const NintendoSwitch2_ProconColors& colors = NINTENDOSWITCH2_OFFICIAL_PROCON_COLORS()[index];
        colors.write_to_profile(profile);
        if (NINTENDOSWITCH2_STOCK_LIKE_PROCON_COLORS().contains(colors.name)){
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
        if (seed & 0x10000000){
            profile.official_name.clear();
            profile.grip_color ^= 0xffffff;
        }
        break;
    }

    return profile;
}




uint8_t NintendoSwitch2_ProconSettingsRow::design_format() const{
    const std::vector<uint8_t>& designs = NINTENDOSWITCH2_PROCON_DESIGNS();
    size_t index = design.index();
    if (index >= designs.size()){
        return designs[0];
    }
    return designs[index];
}
void NintendoSwitch2_ProconSettingsRow::set_design_format(uint8_t format){
    const std::vector<uint8_t>& designs = NINTENDOSWITCH2_PROCON_DESIGNS();
    for (size_t c = 0; c < designs.size(); c++){
        if (designs[c] == format){
            design.set_by_index(c);
            return;
        }
    }
    design.set_by_index(0);
}
NintendoSwitch2_ProconSettingsRow::~NintendoSwitch2_ProconSettingsRow(){
    randomize.remove_listener(static_cast<ButtonListener&>(*this));
    official_color.remove_listener(*this);
    right_stick_skirt_color.remove_listener(*this);
    left_stick_skirt_color.remove_listener(*this);
    stick_cap_color.remove_listener(*this);
    right_trigger_color.remove_listener(*this);
    left_trigger_color.remove_listener(*this);
    grip_color.remove_listener(*this);
    accent_color.remove_listener(*this);
    body_color.remove_listener(*this);
    button_color.remove_listener(*this);
}
NintendoSwitch2_ProconSettingsRow::NintendoSwitch2_ProconSettingsRow(EditableTableOption& parent_table, bool random_profile)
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
        0xE6E6E6, 0xE6E6E6
    )
    , grip_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x323232, 0x323232
    )
    , left_trigger_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x000000, 0x000000
    )
    , right_trigger_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x000000, 0x000000
    )
    , stick_cap_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x000000, 0x000000
    )
    , left_stick_skirt_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x000000, 0x000000
    )
    , right_stick_skirt_color(
        LockMode::UNLOCK_WHILE_RUNNING,
        false,
        0x000000, 0x000000
    )
    , design(
        NINTENDOSWITCH2_PROCON_DESIGN_DATABASE(),
        LockMode::UNLOCK_WHILE_RUNNING,
        0
    )
    , official_color(
        NINTENDOSWITCH2_PROCON_DATABASE(),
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
    add_option(accent_color, "Accent / Backplate");
    add_option(grip_color, "Grip");
    add_option(left_trigger_color, "Trigger (L)");
    add_option(right_trigger_color, "Trigger (R)");
    add_option(stick_cap_color, "Stick Caps");
    add_option(left_stick_skirt_color, "Stick Skirt (L)");
    add_option(right_stick_skirt_color, "Stick Skirt (R)");
    add_option(design, "Design");
    add_option(randomize, "Randomize");
    add_option(official_color, "Official Color");

    if (random_profile){
        set_profile(NintendoSwitch2_ProconSettingsTable::random_profile(nullptr));
    }

    button_color.add_listener(*this);
    body_color.add_listener(*this);
    accent_color.add_listener(*this);
    grip_color.add_listener(*this);
    left_trigger_color.add_listener(*this);
    right_trigger_color.add_listener(*this);
    stick_cap_color.add_listener(*this);
    left_stick_skirt_color.add_listener(*this);
    right_stick_skirt_color.add_listener(*this);
    official_color.add_listener(*this);
    randomize.add_listener(static_cast<ButtonListener&>(*this));
}
std::unique_ptr<EditableTableRow> NintendoSwitch2_ProconSettingsRow::clone() const{
    std::unique_ptr<NintendoSwitch2_ProconSettingsRow> ret(new NintendoSwitch2_ProconSettingsRow(parent(), false));
    ret->name.set((std::string)name);
    ret->controller_mac_address = controller_mac_address;
    ret->button_color.set(button_color);
    ret->body_color.set(body_color);
    ret->accent_color.set(accent_color);
    ret->grip_color.set(grip_color);
    ret->left_trigger_color.set(left_trigger_color);
    ret->right_trigger_color.set(right_trigger_color);
    ret->stick_cap_color.set(stick_cap_color);
    ret->left_stick_skirt_color.set(left_stick_skirt_color);
    ret->right_stick_skirt_color.set(right_stick_skirt_color);
    ret->design.set_by_index(design.index());
    ret->official_color.set_by_index(official_color.index());
    return ret;
}
void NintendoSwitch2_ProconSettingsRow::on_config_value_changed(void* object){
    if (
        object == &button_color ||
        object == &body_color ||
        object == &accent_color ||
        object == &grip_color ||
        object == &left_trigger_color ||
        object == &right_trigger_color ||
        object == &stick_cap_color ||
        object == &left_stick_skirt_color ||
        object == &right_stick_skirt_color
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

        NintendoSwitch2_ProControllerProfile profile{};
        NINTENDOSWITCH2_OFFICIAL_PROCON_COLORS()[index - 1].write_to_profile(profile);
        this->set_profile(profile);

        m_pending_official_load--;
    }catch (...){
        m_pending_official_load--;
        throw;
    }
}
void NintendoSwitch2_ProconSettingsRow::on_press(ButtonCell& button){
    set_profile(NintendoSwitch2_ProconSettingsTable::random_profile(nullptr));
}




NintendoSwitch2_ProconSettingsTable::NintendoSwitch2_ProconSettingsTable()
    : EditableTableOption_t<NintendoSwitch2_ProconSettingsRow>(
        "<b>NS2: Pro Controller:</b>",
        LockMode::UNLOCK_WHILE_RUNNING
    )
{}
std::vector<std::string> NintendoSwitch2_ProconSettingsTable::make_header() const{
    return std::vector<std::string>{
        "Name",
        "MAC Address",
        "Button",
        "Body",
        "Accent / Backplate",
        "Grip",
        "Trigger (L)",
        "Trigger (R)",
        "Stick Caps",
        "Stick Skirt (L)",
        "Stick Skirt (R)",
        "Design",
        "",
        "Quick Select",
    };
}
NintendoSwitch2_ProControllerProfile NintendoSwitch2_ProconSettingsTable::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
    NintendoSwitch2_ProControllerProfile profile{};

    bool found = false;
    this->run_on_all_rows([&](const NintendoSwitch2_ProconSettingsRow& row){
        if (row.controller_mac_address != mac_address){
            return false;
        }

        global_logger_tagged().log("NintendoSwitch2_ProconSettingsTable: Found matching MAC address. Loading profile...");
        found = true;
        profile = row;
        return true;
    });

    if (found){
        return profile;
    }

    global_logger_tagged().log("NintendoSwitch2_ProconSettingsTable: Creating new profile...");

    profile = random_profile(mac_address);

    std::unique_ptr<NintendoSwitch2_ProconSettingsRow> row(new NintendoSwitch2_ProconSettingsRow(*this, false));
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
