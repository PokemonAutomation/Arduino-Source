/*  Nintendo Switch Pro Controller Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_ProconSettings_H
#define PokemonAutomation_NintendoSwitch_ProconSettings_H

#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{



class ProconSettingsRow : public ControllerSettingsRow<ProControllerProfile>{
public:
    ProconSettingsRow(EditableTableOption& parent_table, bool random_profile = true)
        : ControllerSettingsRow<ProControllerProfile>(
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

class ProconSettingsTable : public ControllerSettingsTable_t<ProControllerProfile>{
public:
    using Base = ControllerSettingsTable_t<ProControllerProfile>;
    ProconSettingsTable();
    virtual ControllerType controller_type() const override{
        return ControllerType::NintendoSwitch_WirelessProController;
    }
    virtual std::unique_ptr<EditableTableRow> make_row() override{
        return std::unique_ptr<EditableTableRow>(new ProconSettingsRow(*this));
    }
    virtual std::vector<std::string> make_header() const override;
};




}
}
#endif