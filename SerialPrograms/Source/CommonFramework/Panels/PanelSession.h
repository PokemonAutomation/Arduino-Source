/*  Panel Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PanelSession_H
#define PokemonAutomation_PanelSession_H

#include "Common/Cpp/UiWrapper.h"
#include "Integrations/ProgramTrackerInterfaces.h"
#include "PanelDescriptor.h"

class QWidget;

namespace PokemonAutomation{

class JsonValue;

//  Class to represent one instance of a pokemon automation program.
//  Since programs are listed in the program panels, so this class is called PanelSession.
//  Its derived classes hold all the program data and program logic. It also calls
//  `make_widget()` to generate the UI for the program.
class PanelSession : public UiState<PanelSession>, public TrackablePanel{
public:
    explicit PanelSession(const PanelDescriptor& descriptor);
    virtual ~PanelSession() = default;

    const PanelDescriptor& descriptor() const{ return m_descriptor; }

    //  A unique ID generated when a `PanelSession` is created.
    uint64_t tracking_id() const{ return m_tracking_id; }

    void save_settings() const;


public:
    virtual void restore_defaults(){}
    virtual JsonValue to_json() const override;
    virtual void load_json(const JsonValue& json) override;
    void load_json_from_global();


protected:
    const PanelDescriptor& m_descriptor;

private:
    const uint64_t m_tracking_id;
};



}
#endif
