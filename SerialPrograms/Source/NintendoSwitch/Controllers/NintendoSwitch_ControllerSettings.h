/*  Nintendo Switch Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ControllerSettings_H
#define PokemonAutomation_NintendoSwitch_ControllerSettings_H

#include <string>
#include <vector>
#include <memory>
#include <set>
#include <chrono>
#include "Common/CRC32/pabb_CRC32.h"
#include "CommonFramework/Logging/Logger.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/ColorOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/MacAddressOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "Controllers/ControllerTypes.h"

namespace PokemonAutomation{
namespace NintendoSwitch{

#ifdef QT_CORE_LIB
//  Forces the console settings panel to load and save (tech-debt hack;
//  see the usage in ControllerSettingsTable_t::get_or_make_profile).
void console_settings_panel_force_save();
#endif



struct ProControllerProfile{
    uint32_t button_color;
    uint32_t body_color;
    uint32_t left_grip;
    uint32_t right_grip;
    std::string official_name;
};
struct JoyconProfile{
    uint32_t button_color;
    uint32_t body_color;
    std::string official_name;
};

//  One official color preset. The same preset can be applied to either a
//  Pro Controller row or a Joy-Con row.
struct ControllerColors{
    std::string name;

    ControllerColors(std::string p_name)
        : name(std::move(p_name))
    {}
    virtual ~ControllerColors() = default;
    virtual void write_to_procon_profile(ProControllerProfile& profile, ControllerType controller) const = 0;
    virtual void write_to_joycon_profile(JoyconProfile& profile, ControllerType controller) const = 0;
};

//  All the official color presets, Joy-Con colors first.
const std::vector<const ControllerColors*>& OFFICIAL_CONTROLLER_COLORS();

//  The Quick Select dropdown database (index 0 is "Custom").
const std::shared_ptr<const StringSelectDatabase>& CONTROLLER_DATABASE();

std::string controller_settings_description(std::string name);


inline uint32_t average_colors(uint32_t x, uint32_t y){
    //  Average the two button colors.
    uint32_t red = ((x >> 16) & 0xff) + ((y >> 16) & 0xff);
    uint32_t green = ((x >> 8) & 0xff) + ((y >> 8) & 0xff);
    uint32_t blue = ((x >> 0) & 0xff) + ((y >> 0) & 0xff);
    red /= 2;
    green /= 2;
    blue /= 2;
    return (red << 16) | (green << 8) | (blue << 0);
}

inline uint32_t invert_RGB32(uint32_t x){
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

inline bool is_black(uint32_t x){
    uint8_t r = (uint8_t)(x >> 16);
    uint8_t g = (uint8_t)(x >>  8);
    uint8_t b = (uint8_t)(x >>  0);
    return r < 0x20 && g < 0x20 && b < 0x20;
}




//  One row of a controller settings table. Each table is bound to a single
//  controller type, so the row does not carry a controller cell; the type is
//  fixed by the table the row belongs to. Joy-Con rows do not use the grip
//  colors, so those cells are not shown for them.
template <typename ProfileType>
class ControllerSettingsRow
    : public EditableTableRow
    , public ConfigOption::Listener
    , private ButtonListener
{
public:
    ~ControllerSettingsRow();
    ControllerSettingsRow(
        EditableTableOption& parent_table,
        ControllerType controller,
        bool random_profile = true
    );

    ControllerType controller_type() const{ return m_controller_type; }

    operator ProfileType() const{
        ProfileType profile{};
        profile.button_color = button_color;
        profile.body_color = body_color;
        profile.official_name = official_color.slug();
        if constexpr (requires { profile.left_grip; }){
            profile.left_grip = left_grip;
            profile.right_grip = right_grip;
        }
        return profile;
    }
    void set_profile(const ProfileType& profile){
        button_color.set(profile.button_color);
        body_color.set(profile.body_color);
        if constexpr (requires { profile.left_grip; }){
            left_grip.set(profile.left_grip);
            right_grip.set(profile.right_grip);
        }
        official_color.set_by_slug(profile.official_name);
    }

    //  Picks a random official color scheme, shuffled up.
    static ProfileType random_profile(
        ControllerType controller,
        const uint8_t* mac_address
    );

protected:
    //  Copies all the user-editable cells from another row. Listeners and the
    //  controller type are not copied.
    void copy_fields_from(const ControllerSettingsRow& other);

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
    const ControllerType m_controller_type;
    std::atomic<size_t> m_pending_official_load;
};


//  A settings table bound to a single controller type. Rows are keyed by MAC
//  address alone since the controller type is implied by the table.
template <typename ProfileType>
class ControllerSettingsTable_t : public EditableTableOption{
public:
    using EditableTableOption::EditableTableOption;

    //  The controller type whose colors this table configures.
    virtual ControllerType controller_type() const = 0;

    ProfileType get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );
};



template <typename ProfileType>
ControllerSettingsRow<ProfileType>::~ControllerSettingsRow(){
    randomize.remove_listener(static_cast<ButtonListener&>(*this));
    official_color.remove_listener(*this);
    button_color.remove_listener(*this);
    left_grip.remove_listener(*this);
    right_grip.remove_listener(*this);
}
template <typename ProfileType>
ControllerSettingsRow<ProfileType>::ControllerSettingsRow(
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
    , m_controller_type(controller)
    , m_pending_official_load(0)
{
    add_option(name, "Name");
    add_option(controller_mac_address, "Controller MAC Address");
    add_option(button_color, "Button");
    add_option(body_color, "Body");

    //  Joy-Cons don't have grips, so those cells are not shown for them.
    if (controller == ControllerType::NintendoSwitch_WirelessProController){
        add_option(left_grip, "Left Grip");
        add_option(right_grip, "Right Grip");
    }

    add_option(randomize, "Randomize");
    add_option(official_color, "Official Color");

    if (random_profile){
        set_profile(this->random_profile(controller, nullptr));
    }

    button_color.add_listener(*this);
    left_grip.add_listener(*this);
    right_grip.add_listener(*this);
    official_color.add_listener(*this);
    randomize.add_listener(static_cast<ButtonListener&>(*this));
}
template <typename ProfileType>
void ControllerSettingsRow<ProfileType>::copy_fields_from(const ControllerSettingsRow& other){
    name.set((std::string)other.name);
    controller_mac_address = other.controller_mac_address;
    button_color.set(other.button_color);
    body_color.set(other.body_color);
    left_grip.set(other.left_grip);
    right_grip.set(other.right_grip);
    official_color.set_by_index(other.official_color.index());
}
template <typename ProfileType>
void ControllerSettingsRow<ProfileType>::on_config_value_changed(void* object){
    if (object == &button_color ||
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

        ProfileType profile{};
        const ControllerColors* colors = OFFICIAL_CONTROLLER_COLORS()[index - 1];
        if constexpr (requires { profile.left_grip; }){
            colors->write_to_procon_profile(profile, m_controller_type);
        }else{
            colors->write_to_joycon_profile(profile, m_controller_type);
        }
        this->set_profile(profile);

        m_pending_official_load--;
    }catch (...){
        m_pending_official_load--;
        throw;
    }

}
template <typename ProfileType>
void ControllerSettingsRow<ProfileType>::on_press(ButtonCell& button){
    set_profile(this->random_profile(m_controller_type, nullptr));
}


template <typename ProfileType>
ProfileType ControllerSettingsRow<ProfileType>::random_profile(
    ControllerType controller,
    const uint8_t* mac_address
){
    const std::vector<const ControllerColors*>& DATABASE = OFFICIAL_CONTROLLER_COLORS();

    //  Ban all colors are the similar to the stock colors.
    static const std::set<std::string> BLACK_LIST{
        "Developer Black",
        "Stock: Grey / Grey",
        "Procon: Stock Black",
        "Procon: Monster Hunter Rise",
        "Procon: Monster Hunter Sunbreak",
    };

    ProfileType profile;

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

        const ControllerColors* colors = DATABASE[index];
        if constexpr (requires { profile.left_grip; }){
            colors->write_to_procon_profile(profile, controller);
        }else{
            colors->write_to_joycon_profile(profile, controller);
        }
        if (BLACK_LIST.contains(profile.official_name)){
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
            profile.body_color = invert_RGB32(profile.body_color);
        }
        if constexpr (requires { profile.left_grip; }){
            if (seed & 0x20000000){
                profile.official_name.clear();
                profile.left_grip = invert_RGB32(profile.left_grip);
            }
            if (seed & 0x10000000){
                profile.official_name.clear();
                profile.right_grip = invert_RGB32(profile.right_grip);
            }
        }

        //  Run blacklists.
        if constexpr (requires { profile.left_grip; }){
            if (is_black(profile.left_grip)){
                continue;
            }
            if (is_black(profile.right_grip)){
                continue;
            }
        }

        break;
    }

//    cout << "name: " << profile.official_name << endl;

    return profile;
}


template <typename ProfileType>
ProfileType ControllerSettingsTable_t<ProfileType>::get_or_make_profile(
    const uint8_t mac_address[6],
    const std::string& name
){
//    cout << "ControllerSettingsTable::get_or_make_profile(): " << this << endl;

    ProfileType profile{};

    bool found = false;
    run_on_all_rows<ControllerSettingsRow<ProfileType>>([&](const ControllerSettingsRow<ProfileType>& row){
        if (row.controller_mac_address != mac_address){
            return false;
        }

        global_logger_tagged().log("ControllerSettingsTable: Found matching MAC address. Loading profile...");
        found = true;
        profile = row;
        return true;
    });

    if (found){
        return profile;
    }

    global_logger_tagged().log("ControllerSettingsTable: Creating new profile...");

    profile = ControllerSettingsRow<ProfileType>::random_profile(controller_type(), mac_address);

    std::unique_ptr<EditableTableRow> row(make_row());
    ControllerSettingsRow<ProfileType>& settings_row =
        static_cast<ControllerSettingsRow<ProfileType>&>(*row);
    settings_row.name.set(name);
    settings_row.controller_mac_address.set(mac_address);
    settings_row.set_profile(profile);

    append_row(std::move(row));
//    PERSISTENT_SETTINGS().write();

#ifdef QT_CORE_LIB
    //  This is brutal (tech-debt). The only way to force the settings to save
    //  is to load the panel. TODO: Redesign panels to allow external editing.
    //  This is also coming in from a different thread (not the main Qt thread).
    console_settings_panel_force_save();
#endif

    return profile;
}




}
}
#endif