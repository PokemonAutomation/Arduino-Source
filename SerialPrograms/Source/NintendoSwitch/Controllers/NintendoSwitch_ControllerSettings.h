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

class ProconControllerSettingsRow : public ControllerSettingsRow{
public:
    ProconControllerSettingsRow(EditableTableOption& parent_table, bool random_profile = true)
        : ControllerSettingsRow(
            parent_table,
            ControllerType::NintendoSwitch_WirelessProController,
            random_profile
        )
    {}
    virtual std::unique_ptr<EditableTableRow> clone() const override{
        std::unique_ptr<ProconControllerSettingsRow> ret(
            new ProconControllerSettingsRow(parent())
        );
        ret->copy_fields_from(*this);
        return ret;
    }
};
class LeftJoyconControllerSettingsRow : public ControllerSettingsRow{
public:
    LeftJoyconControllerSettingsRow(EditableTableOption& parent_table, bool random_profile = true)
        : ControllerSettingsRow(
            parent_table,
            ControllerType::NintendoSwitch_WirelessLeftJoycon,
            random_profile
        )
    {}
    virtual std::unique_ptr<EditableTableRow> clone() const override{
        std::unique_ptr<LeftJoyconControllerSettingsRow> ret(
            new LeftJoyconControllerSettingsRow(parent())
        );
        ret->copy_fields_from(*this);
        return ret;
    }
};
class RightJoyconControllerSettingsRow : public ControllerSettingsRow{
public:
    RightJoyconControllerSettingsRow(EditableTableOption& parent_table, bool random_profile = true)
        : ControllerSettingsRow(
            parent_table,
            ControllerType::NintendoSwitch_WirelessRightJoycon,
            random_profile
        )
    {}
    virtual std::unique_ptr<EditableTableRow> clone() const override{
        std::unique_ptr<RightJoyconControllerSettingsRow> ret(
            new RightJoyconControllerSettingsRow(parent())
        );
        ret->copy_fields_from(*this);
        return ret;
    }
};


//  A settings table bound to a single controller type. Rows are keyed by MAC
//  address alone since the controller type is implied by the table.
template <typename RowType, ControllerType CONTROLLER>
class ControllerSettingsTable_t : public EditableTableOption_t<RowType>{
public:
    using EditableTableOption_t<RowType>::EditableTableOption_t;

    ControllerProfile get_or_make_profile(
        const uint8_t mac_address[6],
        const std::string& name
    );
};

class ProconControllerSettingsTable
    : public ControllerSettingsTable_t<
        ProconControllerSettingsRow,
        ControllerType::NintendoSwitch_WirelessProController
    >{
public:
    using Base = ControllerSettingsTable_t<
        ProconControllerSettingsRow,
        ControllerType::NintendoSwitch_WirelessProController
    >;
    ProconControllerSettingsTable();
    virtual std::vector<std::string> make_header() const override;
};
class LeftJoyconControllerSettingsTable
    : public ControllerSettingsTable_t<
        LeftJoyconControllerSettingsRow,
        ControllerType::NintendoSwitch_WirelessLeftJoycon
    >{
public:
    using Base = ControllerSettingsTable_t<
        LeftJoyconControllerSettingsRow,
        ControllerType::NintendoSwitch_WirelessLeftJoycon
    >;
    LeftJoyconControllerSettingsTable();
    virtual std::vector<std::string> make_header() const override;
};
class RightJoyconControllerSettingsTable
    : public ControllerSettingsTable_t<
        RightJoyconControllerSettingsRow,
        ControllerType::NintendoSwitch_WirelessRightJoycon
    >{
public:
    using Base = ControllerSettingsTable_t<
        RightJoyconControllerSettingsRow,
        ControllerType::NintendoSwitch_WirelessRightJoycon
    >;
    RightJoyconControllerSettingsTable();
    virtual std::vector<std::string> make_header() const override;
};


}
}
#endif