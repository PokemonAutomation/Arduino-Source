/*  Controller Interface
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Controllers_ControllerDescriptor_H
#define PokemonAutomation_Controllers_ControllerDescriptor_H

#include <string>
#include <memory>
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/UiWrapper.h"
#include "ControllerTypes.h"
#include "Controller.h"

namespace PokemonAutomation{

class JsonValue;
class InterfaceType;
class ControllerDescriptor;
class ControllerConnection;
class ControllerSelectorWidget;




//
//  Represents an entire controller interface.
//
//  For example:
//      -   Serial PABotBase
//      -   Direct USB to X (hypothetical)
//      -   Emulator IPC (hypothetical)
//
//  One instance of this class exists for each interface.
//
class InterfaceType{
public:
    virtual ~InterfaceType() = default;

    virtual std::unique_ptr<ControllerDescriptor> make() const = 0;

    //  Construct a descriptor from a JSON config. (reloading saved controller settings)
    virtual std::unique_ptr<ControllerDescriptor> make(const JsonValue& json) const = 0;

protected:
    static void register_factory(
        ControllerInterface controller_interface,
        std::unique_ptr<InterfaceType> factory
    );
};


//
//  Subclass helper for ControllerType.
//
template <typename DescriptorType>
class InterfaceType_t : public InterfaceType{
public:
    virtual std::unique_ptr<ControllerDescriptor> make() const override{
        return std::make_unique<DescriptorType>();
    }
    virtual std::unique_ptr<ControllerDescriptor> make(const JsonValue& json) const override{
        return DescriptorType::from_json(json);
    }

private:
    static int register_class(){
        InterfaceType::register_factory(
            DescriptorType::INTERFACE_NAME,
            std::make_unique<InterfaceType_t<DescriptorType>>()
        );
        return 0;
    }
    static int initializer;
};
template <typename DescriptorType>
int InterfaceType_t<DescriptorType>::initializer = register_class();




//
//  Represents a user-selectable controller. When the user clicks on the
//  "Controller" dropdown, every item in that list corresponds to an instance
//  of this class.
//
class ControllerDescriptor{
public:
    const ControllerInterface interface_type;

    ControllerDescriptor(ControllerInterface p_interface_type)
        : interface_type(p_interface_type)
    {}
    virtual ~ControllerDescriptor() = default;

public:
    virtual bool operator==(const ControllerDescriptor& x) const = 0;
    virtual std::string display_name() const = 0;

public:
    virtual JsonValue to_json() const = 0;

public:
    virtual std::unique_ptr<ControllerConnection> open_connection(Logger& logger) const = 0;
    virtual std::unique_ptr<AbstractController> make_controller(
        Logger& logger,
        ControllerConnection& connection,
        ControllerType controller_type
    ) const = 0;
};


//
//  UI anchor for a controller descriptor.
//
//  A session is a transient object that spawns the selector widget for the
//  current descriptor. It is created on demand (when the selector builds its
//  per-interface widget), used once, and then discarded -- the controller may
//  have changed by the next time it is needed. A session never owns the
//  descriptor; the ControllerOption cache does. This keeps the descriptor a
//  pure data type with no UI dependency.
//
class ControllerDescriptorSession : public UiState<>{
public:
    ControllerDescriptorSession(const ControllerDescriptor& descriptor)
        : m_descriptor(descriptor)
    {}
    virtual ~ControllerDescriptorSession() = default;

    //  The selector widget is spawned via make_ui_component(), inherited from
    //  UiState<>: params is the QWidget* parent (or null). If parent is
    //  non-null, the returned component is owned by the parent (Qt
    //  parent-child) and the wrapper does not take ownership.

    const ControllerDescriptor& descriptor() const{
        return m_descriptor;
    }

protected:
    const ControllerDescriptor& m_descriptor;  //  Non-owning reference.
};


//
//  Registry of session factories, keyed by controller interface. Each selector
//  widget registers the factory for its descriptor type, so adding a new
//  interface does not require editing this file.
//
using ControllerDescriptorSessionFactory =
    std::unique_ptr<ControllerDescriptorSession> (*)(const ControllerDescriptor&);

void register_controller_descriptor_session_factory(
    ControllerInterface interface_type,
    ControllerDescriptorSessionFactory factory
);

//  Creates the session for the descriptor's interface. Returns nullptr if the
//  interface has no registered session factory.
std::unique_ptr<ControllerDescriptorSession> make_controller_descriptor_session(
    const ControllerDescriptor& descriptor
);











}
#endif
