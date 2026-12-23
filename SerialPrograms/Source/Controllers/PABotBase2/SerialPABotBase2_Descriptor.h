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

private:
    std::string m_name;
};


//
//  Transient UI session that spawns the SerialPABotBase2 selector widget. It is
//  the registered session factory for ControllerInterface::SerialPABotBase2.
//
class SerialPABotBase2_SelectorSession : public ControllerDescriptorSession{
public:
    SerialPABotBase2_SelectorSession(const ControllerDescriptor& descriptor)
        : ControllerDescriptorSession(descriptor)
    {}
    virtual UiWrapper make_ui_component(QWidget* parent) override;

private:
    static std::unique_ptr<ControllerDescriptorSession> make_session(const ControllerDescriptor& descriptor);
    static int register_session_factory();
    static int initializer;
};



}
}
#endif
