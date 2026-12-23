/*  sys-botbase Descriptor
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Controllers_SysbotBase_Descriptor_H
#define PokemonAutomation_Controllers_SysbotBase_Descriptor_H

#include "Controllers/ControllerDescriptor.h"

namespace PokemonAutomation{
namespace SysbotBase{



class TcpSysbotBase_Descriptor : public ControllerDescriptor{
public:
    static constexpr ControllerInterface INTERFACE_NAME = ControllerInterface::TcpSysbotBase;


public:
    TcpSysbotBase_Descriptor()
        : ControllerDescriptor(INTERFACE_NAME)
    {}
    TcpSysbotBase_Descriptor(std::string url)
        : ControllerDescriptor(INTERFACE_NAME)
        , m_url(std::move(url))
    {}

    //  JSON config -> fresh descriptor. (Called by InterfaceType_t::make(json).)
    static std::unique_ptr<TcpSysbotBase_Descriptor> from_json(const JsonValue& json);

    const std::string& url() const{
        return m_url;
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


private:
    std::string m_url;
};


//
//  Transient UI session that spawns the TcpSysbotBase selector widget. It is
//  the registered session factory for ControllerInterface::TcpSysbotBase.
//
class TcpSysbotBase_SelectorSession
    : public UiState<TcpSysbotBase_SelectorSession, ControllerDescriptorSession>{
public:
    TcpSysbotBase_SelectorSession(const ControllerDescriptor& descriptor)
        : UiState<TcpSysbotBase_SelectorSession, ControllerDescriptorSession>(descriptor)
    {}

    //  make_ui_component() is provided by UiState<>; the widget factory is
    //  registered by RegisterUiStateQtWidget<the selector widget>.

    //  Session-creation factory for the interface_type registry.
    static std::unique_ptr<ControllerDescriptorSession> make_session(const ControllerDescriptor& descriptor);
    static int register_session_factory();
    static int initializer;
};







}
}
#endif
