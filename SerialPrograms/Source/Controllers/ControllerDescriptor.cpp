/*  Controller Interface
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <map>
#include <memory>
#include "Common/Cpp/Exceptions.h"
#include "ControllerTypeStrings.h"
#include "ControllerDescriptor.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{



//
//  Map of controller interface -> session factory. Populated by the static
//  initializer of each selector widget.
//
static std::map<ControllerInterface, ControllerDescriptorSessionFactory>& DESCRIPTOR_SESSION_FACTORIES(){
    static std::map<ControllerInterface, ControllerDescriptorSessionFactory> instance;
    return instance;
}


void register_controller_descriptor_session_factory(
    ControllerInterface interface_type,
    ControllerDescriptorSessionFactory factory
){
    auto ret = DESCRIPTOR_SESSION_FACTORIES().emplace(interface_type, factory);
    if (!ret.second){
        throw InternalProgramError(
            nullptr, PA_CURRENT_FUNCTION,
            "Duplicate descriptor session factory: " + CONTROLLER_INTERFACE_STRINGS.get_string(interface_type)
        );
    }
}


std::unique_ptr<ControllerDescriptorSession> make_controller_descriptor_session(
    const ControllerDescriptor& descriptor
){
    auto& factories = DESCRIPTOR_SESSION_FACTORIES();
    auto iter = factories.find(descriptor.interface_type);
    if (iter == factories.end()){
        return nullptr;
    }
    return iter->second(descriptor);
}




}
