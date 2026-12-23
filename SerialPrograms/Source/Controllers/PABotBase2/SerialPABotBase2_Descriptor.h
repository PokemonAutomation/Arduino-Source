/*  Serial Port (PABotBase2) Interface
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Controllers_SerialPABotBase2_Descriptor_H
#define PokemonAutomation_Controllers_SerialPABotBase2_Descriptor_H

#include "Controllers/ControllerDescriptor.h"

namespace PokemonAutomation{
namespace SerialPABotBase{



class SerialPABotBase2_Descriptor : public ControllerDescriptor{
public:
    static constexpr ControllerInterface INTERFACE_NAME = ControllerInterface::SerialPABotBase2;


public:
    SerialPABotBase2_Descriptor()
        : ControllerDescriptor(INTERFACE_NAME)
    {}
    SerialPABotBase2_Descriptor(std::string name)
        : ControllerDescriptor(INTERFACE_NAME)
        , m_name(std::move(name))
    {}

    //  JSON config -> fresh descriptor. (Called by InterfaceType_t::make(json).)
    static std::unique_ptr<SerialPABotBase2_Descriptor> from_json(const JsonValue& json);

    const std::string& name() const{
        return m_name;
    }

    virtual bool operator==(const ControllerDescriptor& x) const override;
    virtual std::string display_name() const override;

    virtual JsonValue to_json() const override;

    virtual std::unique_ptr<ControllerConnection> open_connection(Logger& logger) const override;
    virtual std::unique_ptr<AbstractController> make_controller(
        Logger& logger,
        ControllerConnection& connection,
        ControllerType controller_type
    ) const override;

    //  Creates the transient UI session that spawns this interface's selector widget.
    virtual std::unique_ptr<ControllerDescriptorSession> make_session() const override;

private:
    std::string m_name;
};


//
//  Transient UI session that spawns the SerialPABotBase2 selector widget. It is
//  the registered session factory for ControllerInterface::SerialPABotBase2.
//
class SerialPABotBase2_SelectorSession
    : public UiState<SerialPABotBase2_SelectorSession, ControllerDescriptorSession>{
public:
    SerialPABotBase2_SelectorSession(const ControllerDescriptor& descriptor)
        : UiState<SerialPABotBase2_SelectorSession, ControllerDescriptorSession>(descriptor)
    {}

    //  make_ui_component() is provided by UiState<>; the widget factory is
    //  registered by RegisterUiStateQtWidget<the selector widget>. The session
    //  itself is created by the descriptor's make_session().
};



}
}
#endif
