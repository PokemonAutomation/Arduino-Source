/*  Nintendo Switch Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ControllerSettings_H
#define PokemonAutomation_NintendoSwitch_ControllerSettings_H

#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/ColorOption.h"
#include "Common/Cpp/Options/MacAddressOption.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Options/EditableTableOption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "Controllers/ControllerTypes.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


struct JoyconProfile;
struct ProControllerProfile;


//  An official color scheme. Every scheme can be applied to every controller type.
struct ControllerColors{
    std::string name;

    ControllerColors(std::string p_name)
        : name(std::move(p_name))
    {}
    virtual ~ControllerColors() = default;
    virtual void write_to_profile(ProControllerProfile& profile) const = 0;
    virtual void write_to_profile(JoyconProfile& profile, ControllerType controller) const = 0;
};

//  Pick a random official color scheme that doesn't look like the stock colors.
//  If "mac_address" is null, use the current time instead.
//  "seed" is updated. Its upper bits can be used for further randomization.
const ControllerColors& random_official_colors(uint32_t& seed, const uint8_t* mac_address);

uint32_t invert_RGB32(uint32_t x);



//  The parts of a row that are the same for all controller types.
//
//  Subclasses add the cells to the table since they decide the columns.
class ControllerSettingsRow
    : public EditableTableRow
    , public ConfigOption::Listener
    , private ButtonListener
{
protected:
    ControllerSettingsRow(EditableTableOption& parent_table);

    //  Call these at the end of the subclass constructor and at the start of
    //  the subclass destructor.
    void add_listeners();
    void remove_listeners();

    void copy_from(const ControllerSettingsRow& row);

    //  Call this when the user changes a color.
    void set_to_custom();

    virtual void load_official_colors(const ControllerColors& colors) = 0;
    virtual void on_config_value_changed(void* object) override;

public:
    StringCell name;
    MacAddressCell controller_mac_address;
    ColorCell button_color;
    ColorCell body_color;
    StringSelectCell official_color;
    ButtonCell randomize;

private:
    std::atomic<size_t> m_pending_official_load;
};


//  The parts of a table that are the same for all controller types.
class ControllerSettingsTable : public EditableTableOption{
protected:
    ControllerSettingsTable(std::string label);

    //  Returns null if there is no row with this MAC address.
    std::shared_ptr<const ControllerSettingsRow> find_row(const uint8_t mac_address[6]) const;

    //  Add the row to the table and save the settings.
    void add_row(
        std::unique_ptr<ControllerSettingsRow> row,
        const uint8_t mac_address[6],
        const std::string& name
    );
};


}
}
#endif
