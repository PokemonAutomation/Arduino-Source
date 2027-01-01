/*  Serial Port (PABotBase2) Interface
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Json/JsonValue.h"
#include "Controllers/ControllerTypeStrings.h"
#ifdef QT_CORE_LIB
#include "CommonFramework/Options/DeviceDropdownAliases.h"
#include "Controllers/SerialPort/SerialPortPollerQt.h"
#endif

#include "Controllers/StandardHid/StandardHid_Keyboard_PABotBase2.h"
#include "NintendoSwitch/Controllers/PABotBase2/NintendoSwitch_PABotBase2_WiredController.h"
#include "NintendoSwitch/Controllers/PABotBase2/NintendoSwitch_PABotBase2_ProController.h"
#include "NintendoSwitch/Controllers/PABotBase2/NintendoSwitch_PABotBase2_Joycon.h"
#include "NintendoSwitch/Controllers/PABotBase2/NintendoSwitch2_PABotBase2_Joycon.h"
#include "NintendoSwitch/Controllers/PABotBase2/NintendoSwitch2_PABotBase2_ProController.h"

#include "SerialPABotBase2_Connection.h"
#include "SerialPABotBase2_Descriptor.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{

template class InterfaceType_t<SerialPABotBase::SerialPABotBase2_Descriptor>;

namespace SerialPABotBase{


std::unique_ptr<ControllerDescriptorSession> SerialPABotBase2_Descriptor::make_session() const{
    return std::make_unique<SerialPABotBase2_SelectorSession>(*this);
}




bool SerialPABotBase2_Descriptor::operator==(const ControllerDescriptor& x) const{
    if (typeid(*this) != typeid(x)){
        return false;
    }
    return m_name == static_cast<const SerialPABotBase2_Descriptor&>(x).m_name;
}


std::string SerialPABotBase2_Descriptor::display_name() const{
    if (m_name.empty()){
        return "(none)";
    }
#ifdef QT_CORE_LIB
    if (auto alias = device_dropdown_name(DeviceAliasType::SERIAL, m_name)){
        return *alias;
    }
#endif
    return m_name;
}
JsonValue SerialPABotBase2_Descriptor::to_json() const{
    return m_name;
}
std::unique_ptr<SerialPABotBase2_Descriptor> SerialPABotBase2_Descriptor::from_json(const JsonValue& json){
    const std::string* name = json.to_string();
    if (name != nullptr && !name->empty()){
        return std::make_unique<SerialPABotBase2_Descriptor>(*name);
    }
    return std::make_unique<SerialPABotBase2_Descriptor>();
}

std::unique_ptr<ControllerConnection> SerialPABotBase2_Descriptor::open_connection(Logger& logger) const{
#ifdef QT_CORE_LIB
    SerialPortPoller::instance().begin_refresh_now();
#endif
    if (m_name.empty()){
        return nullptr;
    }
    return std::unique_ptr<ControllerConnection>(
        new SerialPABotBase2_Connection(logger, m_name)
    );
}
std::unique_ptr<AbstractController> SerialPABotBase2_Descriptor::make_controller(
    Logger& logger,
    ControllerConnection& connection,
    ControllerType controller_type
) const{
    switch (controller_type){
    case ControllerType::HID_Keyboard:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::StandardHid::PABotBase2_Keyboard(
                logger,
                static_cast<PABotBase2::Connection&>(connection)
            )
        );
    case ControllerType::NintendoSwitch_WiredController:
    case ControllerType::NintendoSwitch2_WiredController:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch::PABotBase2_WiredController(
                logger,
                static_cast<PABotBase2::Connection&>(connection)
            )
        );

    case ControllerType::NintendoSwitch_WiredProController:
    case ControllerType::NintendoSwitch_WirelessProController:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch::PABotBase2_ProController(
                logger,
                static_cast<PABotBase2::Connection&>(connection),
                controller_type
            )
        );

    case ControllerType::NintendoSwitch_WiredLeftJoycon:
    case ControllerType::NintendoSwitch_WirelessLeftJoycon:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch::PABotBase2_LeftJoycon(
                logger,
                static_cast<PABotBase2::Connection&>(connection),
                controller_type
            )
        );

    case ControllerType::NintendoSwitch_WiredRightJoycon:
    case ControllerType::NintendoSwitch_WirelessRightJoycon:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch::PABotBase2_RightJoycon(
                logger,
                static_cast<PABotBase2::Connection&>(connection),
                controller_type
            )
        );

    case ControllerType::NintendoSwitch2_WiredProController:
    case ControllerType::NintendoSwitch2_WirelessProController:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch2::PABotBase2_ProController(
                logger,
                static_cast<PABotBase2::Connection&>(connection),
                controller_type
            )
        );

    case ControllerType::NintendoSwitch2_WiredLeftJoycon:
    case ControllerType::NintendoSwitch2_WirelessLeftJoycon:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch2::PABotBase2_LeftJoycon(
                logger,
                static_cast<PABotBase2::Connection&>(connection),
                controller_type
            )
        );

    case ControllerType::NintendoSwitch2_WiredRightJoycon:
    case ControllerType::NintendoSwitch2_WirelessRightJoycon:
        return std::unique_ptr<AbstractController>(
            new PokemonAutomation::NintendoSwitch2::PABotBase2_RightJoycon(
                logger,
                static_cast<PABotBase2::Connection&>(connection),
                controller_type
            )
        );


    default:;
    }

    logger.log(
        std::string("Unsupported Controller Type: ") + CONTROLLER_TYPE_STRINGS.get_string(controller_type),
        COLOR_RED
    );
    return nullptr;
}







}
}
