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



class SerialPABotBase2_Descriptor : public UiState<const SerialPABotBase2_Descriptor&, ControllerDescriptor>{
public:
    static constexpr ControllerInterface INTERFACE_NAME = ControllerInterface::SerialPABotBase2;


public:
    SerialPABotBase2_Descriptor()
        : UiState<const SerialPABotBase2_Descriptor&, ControllerDescriptor>(INTERFACE_NAME)
    {}
    SerialPABotBase2_Descriptor(std::string name)
        : UiState<const SerialPABotBase2_Descriptor&, ControllerDescriptor>(INTERFACE_NAME)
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



}
}
#endif
