/*  Nintendo Switch Controller Settings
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
#include "Joycon/NintendoSwitch_JoyconSettings.h"
#include "Procon/NintendoSwitch_ProconSettings.h"
#include "NintendoSwitch_ControllerSettings.h"

//#include <iostream>
//using std::cout;
//using std::endl;
//#include "Common/Cpp/PrettyPrint.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


uint32_t average_colors(uint32_t x, uint32_t y){
    //  Average the two button colors.
    uint32_t red = ((x >> 16) & 0xff) + ((y >> 16) & 0xff);
    uint32_t green = ((x >> 8) & 0xff) + ((y >> 8) & 0xff);
    uint32_t blue = ((x >> 0) & 0xff) + ((y >> 0) & 0xff);
    red /= 2;
    green /= 2;
    blue /= 2;
    return (red << 16) | (green << 8) | (blue << 0);
}



struct JoyconColors : public ControllerColors{
    uint32_t left_body;
    uint32_t left_buttons;
    uint32_t right_body;
    uint32_t right_buttons;

    JoyconColors(
        std::string p_name,
        uint32_t p_left_body,
        uint32_t p_left_button,
        uint32_t p_right_body,
        uint32_t p_right_buttons
    )
        : ControllerColors(std::move(p_name))
        , left_body(p_left_body)
        , left_buttons(p_left_button)
        , right_body(p_right_body)
        , right_buttons(p_right_buttons)
    {}

    virtual void write_to_profile(ProControllerProfile& profile) const override{
        profile.official_name = name;
        //  Set the grips to the joycon colors.
        profile.left_grip = left_body;
        profile.right_grip = right_body;
        profile.body_color = average_colors(left_buttons, right_buttons);
        profile.button_color = average_colors(left_body, right_body);
    }
    virtual void write_to_profile(JoyconProfile& profile, ControllerType controller) const override{
        profile.official_name = name;
        switch (controller){
        case ControllerType::NintendoSwitch_WiredLeftJoycon:
        case ControllerType::NintendoSwitch_WirelessLeftJoycon:
            profile.button_color = left_buttons;
            profile.body_color = left_body;
            break;
        case ControllerType::NintendoSwitch_WiredRightJoycon:
        case ControllerType::NintendoSwitch_WirelessRightJoycon:
            profile.button_color = right_buttons;
            profile.body_color = right_body;
            break;
        default:;
        }
    }
};
struct ProconColors : public ControllerColors{
    uint32_t left_grip;
    uint32_t right_grip;
    uint32_t body;
    uint32_t buttons;

    ProconColors(
        std::string p_name,
        uint32_t p_left_grip,
        uint32_t p_right_grip,
        uint32_t p_body,
        uint32_t p_buttons
    )
        : ControllerColors(std::move(p_name))
        , left_grip(p_left_grip)
        , right_grip(p_right_grip)
        , body(p_body)
        , buttons(p_buttons)
    {}

    virtual void write_to_profile(ProControllerProfile& profile) const override{
        profile.official_name = name;
        profile.left_grip = left_grip;
        profile.right_grip = right_grip;
        profile.body_color = body;
        profile.button_color = buttons;
    }
    virtual void write_to_profile(JoyconProfile& profile, ControllerType controller) const override{
        profile.official_name = name;
        switch (controller){
        case ControllerType::NintendoSwitch_WiredLeftJoycon:
        case ControllerType::NintendoSwitch_WirelessLeftJoycon:
            profile.button_color = buttons;
            profile.body_color = left_grip;
            break;
        case ControllerType::NintendoSwitch_WiredRightJoycon:
        case ControllerType::NintendoSwitch_WirelessRightJoycon:
            profile.button_color = buttons;
            profile.body_color = right_grip;
            break;
        default:;
        }
    }
};

const std::vector<JoyconColors>& OFFICIAL_JOYCON_COLORS0(){
    //  From: https://switchbrew.org/wiki/Joy-Con#Colors
    const static std::vector<JoyconColors> database{
        {"Developer Black",                     0x313131, 0x0F0F0F, 0x313131, 0x0F0F0F},

        {"Stock: Grey / Grey",                  0x828282, 0x0F0F0F, 0x828282, 0x0F0F0F},
        {"Stock: Neon Blue / Neon Red",         0x0AB9E6, 0x001E1E, 0xFF3C28, 0x1E0A0A},
        {"Stock: OLED White",                   0xE6E6E6, 0x323232, 0xE6E6E6, 0x323232},

        {"Neon Red / Neon Blue",                0xFF3C28, 0x1E0A0A, 0x0AB9E6, 0x001E1E},
        {"Blue / Neon Yellow",                  0x4655F5, 0x00000A, 0xE6FF00, 0x142800},
        {"Neon Pink / Neon Green",              0xFF3278, 0x28001E, 0x1EDC00, 0x002800},
        {"Neon Green / Neon Pink",              0x1EDC00, 0x002800, 0xFF3278, 0x28001E},
        {"Neon Purple / Neon Orange",           0xB400E6, 0x140014, 0xFAA005, 0x0F0A00},
        {"Pastel Pink / Pastel Pink",           0xFFAFAF, 0x372D2D, 0xFFAFAF, 0x372D2D},
        {"Pastel Pink / Pastel Yellow",         0xFFAFAF, 0x372D2D, 0xF5FF82, 0x32332D},
        {"Pastel Purple / Pastel Green",        0xF0CBEB, 0x373037, 0xBCFFC8, 0x2D322D},

        {"Super Mario Odyssey Edition Red",                 0xE10F00, 0x280A0A, 0xE10F00, 0x280A0A},
        {"Let's Go! Pikachu and Eevee",                     0xC88C32, 0x281900, 0xFFDC00, 0x322800},
        {"Nintendo Labo Creators Contest Edition",          0xD7AA73, 0x1E1914, 0xD7AA73, 0x1E1914},
        {"Dragon Quest XI S Lotto Edition",                 0x1473FA, 0x00000F, 0x1473FA, 0x00000F},
        {"Disney Tsum Tsum Festival Edition",               0xB400E6, 0x140014, 0xFF3278, 0x28001E},
        {"Animal Crossing: New Horizons Edition",           0x82FF96, 0x0A1E0A, 0x96F5F5, 0x0A1E28},
        {"Fortnite Wildcat Edition",                        0xFFCC00, 0x1A1100, 0x0084FF, 0x000F1E},
        {"Mario Red x Blue Edition",                        0xF04614, 0x1E1914, 0xF04614, 0x1E1914},
        {"Fortnite Fleet Force Edition",                    0x0084FF, 0x000F1E, 0xFFCC00, 0x1A1100},
        {"Legend of Zelda: Skyward Sword Edition",          0x2D50F0, 0x1E0F46, 0x500FC8, 0x00051E},
        {"Splatoon 3 OLED Edition",                         0x6455F5, 0x28282D, 0xC3FA05, 0x1E1E28},
        {"Pokémon: Scarlet x Violet OLED Edition",          0xF07341, 0x322D1E, 0x9650AA, 0x32322D},
        {"Legend of Zelda: Tears of the Kingdom Edition",   0xD2BE69, 0x32322D, 0xD2BE69, 0x32322D},
    };
    return database;
}
const std::vector<ProconColors>& OFFICIAL_PROCON_COLORS0(){
    //  From: https://gbatemp.net/threads/people-with-special-edition-pro-controllers-i-need-your-help-with-colors.627413/
    const static std::vector<ProconColors> database{
        {"Procon: Stock Black",                     0x323232, 0x323232, 0x323232, 0xFFFFFF},    //  This is just a guess.
        {"Procon: Super Smash Bros. Ultimate",      0xFFFFFF, 0xFFFFFF, 0x2D2D2D, 0xE6E6E6},
        {"Procon: Monster Hunter Rise",             0x474646, 0x474646, 0x2E2D2D, 0xE7E6E6},
        {"Procon: Monster Hunter Sunbreak",         0x464646, 0x464646, 0x2D2E2D, 0xE7E6E6},
        {"Procon: Zelda Tears of the Kingdom",      0x464646, 0xFFFFFF, 0x2D2D2D, 0xE6E6E6},
//        {"Procon: Xenoblade Chronicles 2",          0xFFFFFF, 0xFFFFFF, 0x323132, 0xFFFFFF},    //  The actual values. Switch automatically replaces grips with pink.
        {"Procon: Xenoblade Chronicles 2",          0xff3a66, 0xff3a66, 0x323132, 0xFFFFFF},    //  Grip color is a guess.
        {"Procon: Splatoon 2",                      0x1EDC00, 0xFF3278, 0x2D2D2D, 0xE6E6E6},    //  This is just a guess.
        {"Procon: Splatoon 3",                      0x6455F5, 0xC3FA05, 0x2D2D2D, 0xE6E6E6},
        {"Procon: Splatoon Octopus (unofficial)",   0xFFFF00, 0xFFFF00, 0x5916AC, 0xE6E6E6},
    };
    return database;
}
std::vector<const ControllerColors*> make_OFFICIAL_CONTROLLER_COLORS(){
    std::vector<const ControllerColors*> ret;
    for (const JoyconColors& item : OFFICIAL_JOYCON_COLORS0()){
        ret.emplace_back(&item);
    }
    for (const ProconColors& item : OFFICIAL_PROCON_COLORS0()){
        ret.emplace_back(&item);
    }
    return ret;
}
const std::vector<const ControllerColors*> OFFICIAL_CONTROLLER_COLORS(){
    static const std::vector<const ControllerColors*> database = make_OFFICIAL_CONTROLLER_COLORS();
    return database;
}

StringSelectDatabase make_CONTROLLER_DATABASE(){
    StringSelectDatabase database;
    database.add_entry(StringSelectEntry("Custom", "Custom"));
    for (const JoyconColors& item : OFFICIAL_JOYCON_COLORS0()){
        database.add_entry(
            StringSelectEntry(item.name, item.name)
        );
    }
    for (const ProconColors& item : OFFICIAL_PROCON_COLORS0()){
        database.add_entry(
            StringSelectEntry(item.name, item.name)
        );
    }
    return database;
}
const std::shared_ptr<const StringSelectDatabase>& CONTROLLER_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> database =
        std::make_shared<StringSelectDatabase>(make_CONTROLLER_DATABASE());
    return database;
}





uint32_t invert_RGB32(uint32_t x){
    uint8_t r = (uint8_t)(x >> 16);
    uint8_t g = (uint8_t)(x >>  8);
    uint8_t b = (uint8_t)(x >>  0);
    r = 255 - r;
    g = 255 - g;
    b = 255 - b;
    return
        ((uint32_t)r << 16) |
        ((uint32_t)g <<  8) |
        ((uint32_t)b <<  0);
}

const ControllerColors& random_official_colors(uint32_t& seed, const uint8_t* mac_address){
    const std::vector<const ControllerColors*>& DATABASE = OFFICIAL_CONTROLLER_COLORS();

    //  Ban all colors are the similar to the stock colors.
    static const std::set<std::string> BLACK_LIST{
        "Developer Black",
        "Stock: Grey / Grey",
        "Procon: Stock Black",
        "Procon: Monster Hunter Rise",
        "Procon: Monster Hunter Sunbreak",
    };

    size_t index = 0;
    for (size_t c = 0; c < 100; c++, seed++){
        if (mac_address){
            pabb_crc32c_buffer(&seed, mac_address, 6 * sizeof(uint8_t));
        }else{
            uint64_t seed64 = std::chrono::high_resolution_clock::now().time_since_epoch().count();
            pabb_crc32c_buffer(&seed, &seed64, sizeof(seed64));
        }

        index = seed % DATABASE.size();
//        cout << "index = " << index << ", seed = " << seed << ", size = " << DATABASE.size() << endl;

        if (!BLACK_LIST.contains(DATABASE[index]->name)){
            break;
        }
    }
    return *DATABASE[index];
}





ControllerSettingsRow::ControllerSettingsRow(EditableTableOption& parent_table)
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
    , m_pending_official_load(0)
{}
void ControllerSettingsRow::add_listeners(){
    button_color.add_listener(*this);
//    body_color.add_listener(*this);
    official_color.add_listener(*this);
    randomize.add_listener(static_cast<ButtonListener&>(*this));
}
void ControllerSettingsRow::remove_listeners(){
    randomize.remove_listener(static_cast<ButtonListener&>(*this));
    official_color.remove_listener(*this);
//    body_color.remove_listener(*this);
    button_color.remove_listener(*this);
}
void ControllerSettingsRow::copy_from(const ControllerSettingsRow& row){
    name.set((std::string)row.name);
    controller_mac_address = row.controller_mac_address;
    button_color.set(row.button_color);
    body_color.set(row.body_color);
    official_color.set_by_index(row.official_color.index());
}
void ControllerSettingsRow::set_to_custom(){
    if (m_pending_official_load.load(std::memory_order_relaxed) == 0){
        official_color.set_by_index(0);
    }
}
void ControllerSettingsRow::on_config_value_changed(void* object){
    if (object == &button_color){
        set_to_custom();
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

        load_official_colors(*OFFICIAL_CONTROLLER_COLORS()[index - 1]);

        m_pending_official_load--;
    }catch (...){
        m_pending_official_load--;
        throw;
    }
}




ControllerSettingsTable::ControllerSettingsTable(std::string label)
    : EditableTableOption(std::move(label), LockMode::UNLOCK_WHILE_RUNNING)
{}
std::shared_ptr<const ControllerSettingsRow> ControllerSettingsTable::find_row(
    const uint8_t mac_address[6]
) const{
    for (const std::shared_ptr<EditableTableRow>& item : current_refs()){
        std::shared_ptr<const ControllerSettingsRow> row = std::static_pointer_cast<const ControllerSettingsRow>(item);
        if (row->controller_mac_address == mac_address){
            global_logger_tagged().log("ControllerSettingsTable: Found matching MAC address. Loading profile...");
            return row;
        }
    }
    return nullptr;
}
void ControllerSettingsTable::add_row(
    std::unique_ptr<ControllerSettingsRow> row,
    const uint8_t mac_address[6],
    const std::string& name
){
    global_logger_tagged().log("ControllerSettingsTable: Creating new profile...");

    row->name.set(name);
    row->controller_mac_address.set(mac_address);

    this->append_row(std::move(row));
//    PERSISTENT_SETTINGS().write();

#ifdef QT_CORE_LIB
    //  This is brutal (tech-debt). The only way to force the settings to save
    //  is to load the panel. TODO: Redesign panels to allow external editing.
    //  This is also coming in from a different thread (not the main Qt thread).
    OptionsPanelWrapper<ConsoleSettingsPanel>().make_panel()->save_settings();
#endif
}





}
}
