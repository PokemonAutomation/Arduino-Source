/*  Nintendo Switch Joy-Con Settings
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_JoyconSettings_H
#define PokemonAutomation_NintendoSwitch_JoyconSettings_H

#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerSettings.h"

namespace PokemonAutomation{
namespace NintendoSwitch{



class JoyconSettingsRow : public ControllerSettingsRow<JoyconProfile>{
public:
    JoyconSettingsRow(
        EditableTableOption& parent_table,
        ControllerType controller,
        bool random_profile = true
    )
        : ControllerSettingsRow<JoyconProfile>(parent_table, controller, random_profile)
    {}
    virtual std::unique_ptr<EditableTableRow> clone() const override{
        std::unique_ptr<JoyconSettingsRow> ret(
            new JoyconSettingsRow(parent(), controller_type())
        );
        ret->copy_fields_from(*this);
        return ret;
    }
};

//  One class serves both the left and right Joy-Con tables; the two
//  instances differ only in which side they are bound to.
class JoyconSettingsTable : public ControllerSettingsTable_t<JoyconProfile>{
public:
    using Base = ControllerSettingsTable_t<JoyconProfile>;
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