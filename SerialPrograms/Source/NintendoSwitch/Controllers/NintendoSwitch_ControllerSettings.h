/*  Nintendo Switch Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ControllerSettings_H
#define PokemonAutomation_NintendoSwitch_ControllerSettings_H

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



struct ControllerProfile{
    uint32_t button_color;
    uint32_t body_color;
    uint32_t left_grip;
    uint32_t right_grip;
    std::string official_name;
};

//  One row of a controller settings table. Each table is bound to a single
//  controller type, so the row does not carry a controller cell; the type is
//  fixed by the table the row belongs to. Joy-Con rows do not use the grip
//  colors, so those cells are not shown for them.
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

    operator ControllerProfile() const{
        return {
            button_color,
            body_color,
            left_grip,
            right_grip,
            official_color.slug(),
        };
    }
    void set_profile(const ControllerProfile& profile){
        button_color.set(profile.button_color);
        body_color.set(profile.body_color);
        left_grip.set(profile.left_grip);
        right_grip.set(profile.right_grip);
        official_color.set_by_slug(profile.official_name);
    }

    //  Picks a random official color scheme, shuffled up.
    static ControllerProfile random_profile(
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

class ProconSettingsRow : public ControllerSettingsRow{
public:
    ProconSettingsRow(EditableTableOption& parent_table, bool random_profile = true)
        : ControllerSettingsRow(
            parent_table,
            ControllerType::NintendoSwitch_WirelessProController,
            random_profile
        )
    {}
    virtual std::unique_ptr<EditableTableRow> clone() const override{
        std::unique_ptr<ProconSettingsRow> ret(
            new ProconSettingsRow(parent())
        );
        ret->copy_fields_from(*this);
        return ret;
    }
};
class JoyconSettingsRow : public ControllerSettingsRow{
public:
    JoyconSettingsRow(
        EditableTableOption& parent_table,
        ControllerType controller,
        bool random_profile = true
    )
        : ControllerSettingsRow(parent_table, controller, random_profile)
    {}
    virtual std::unique_ptr<EditableTableRow> clone() const override{
        std::unique_ptr<JoyconSettingsRow> ret(
            new JoyconSettingsRow(parent(), controller_type())
        );
        ret->copy_fields_from(*this);
        return ret;
    }
};


//  A settings table bound to a single controller type. Rows are keyed by MAC
//  address alone since the controller type is implied by the table.
class ControllerSettingsTableBase : public EditableTableOption{
public:
    using EditableTableOption::EditableTableOption;

    //  The controller type whose colors this table configures.
    virtual ControllerType controller_type() const = 0;

    ControllerProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );
};

class ProconSettingsTable : public ControllerSettingsTableBase{
public:
    ProconSettingsTable();
    virtual ControllerType controller_type() const override{
        return ControllerType::NintendoSwitch_WirelessProController;
    }
    virtual std::unique_ptr<EditableTableRow> make_row() override{
        return std::unique_ptr<EditableTableRow>(new ProconSettingsRow(*this));
    }
    virtual std::vector<std::string> make_header() const override;
};

//  One class serves both the left and right Joy-Con tables; the two
//  instances differ only in which side they are bound to.
class JoyconSettingsTable : public ControllerSettingsTableBase{
public:
    JoyconSettingsTable(ControllerType controller);
    virtual ControllerType controller_type() const override{ return m_controller; }
    virtual std::unique_ptr<EditableTableRow> make_row() override{
        return std::unique_ptr<EditableTableRow>(new JoyconSettingsRow(*this, m_controller));
    }
    virtual std::vector<std::string> make_header() const override;

private:
    const ControllerType m_controller;
};


}
}
#endif