/*  SerialPABotBase2 Selector Widget
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Filesystem/Filesystem.h"
#include "SerialPABotBase2_Descriptor.h"
#include "SerialPABotBase2_SelectorWidget.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{

template class RegisterUiStateQtWidget<SerialPABotBase::SerialPABotBase2_SelectorWidget>;

namespace SerialPABotBase{



bool filter_serial_port(const QSerialPortInfo& port){
    //  Exclude ports that are not backed by a USB device. All supported
    //  controllers (Arduino, ESP32, Pico, USB-UART adapters) enumerate over
    //  USB, so Qt can read a USB vendor ID for them from the OS device tree.
    //  Non-USB ports have no vendor ID, e.g.:
    //    - macOS: "cu.debug-console" (built-in SoC UART),
    //      "cu.Bluetooth-Incoming-Port", and "cu.<DeviceName>" Bluetooth
    //      serial ports created for paired devices like headphones.
    //    - Windows: legacy motherboard ports like COM1 and
    //      "Standard Serial over Bluetooth link" ports.
    //    - Linux: onboard UARTs like /dev/ttyS* and Bluetooth /dev/rfcomm*.
    if (!port.hasVendorIdentifier()){
        return false;
    }

#if defined(__APPLE__)
    // exclude tty
    if (port.portName().startsWith("tty.")){
        return false;
    }
#endif

#if defined(__linux__)
    const std::string path = port.systemLocation().toStdString();

    // Exclude devices that don't have Read/Write access
    if (!Filesystem::is_readable(Filesystem::Path(path)) ||
        !Filesystem::is_writable(Filesystem::Path(path))){
        return false;
    }
#endif

    return true;
}




SerialPABotBase2_SelectorWidget::SerialPABotBase2_SelectorWidget(
    ControllerSelectorWidget& parent,
    const ControllerDescriptor* current
)
    : NoWheelCompactComboBox(&parent)
    , m_parent(parent)
{
    SerialPortPoller::instance().begin_refresh_now();

//    cout << "SerialPABotBase(): " << current << endl;
    this->setMaxVisibleItems(32);
//    this->setPlaceholderText("invalid/loading...");
//    this->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);

    if (current == nullptr || current->interface_type != ControllerInterface::SerialPABotBase2){
        std::shared_ptr<ControllerDescriptor> descriptor =
            parent.session().option().get_descriptor_from_cache(ControllerInterface::SerialPABotBase2);
        if (!descriptor){
            descriptor.reset(new SerialPABotBase2_Descriptor());
        }
        parent.session().set_device(descriptor);
    }

    refresh_devices(SerialPortPoller::instance().ports());

    connect(
        this, static_cast<void(QComboBox::*)(int)>(&QComboBox::activated),
        &parent, [this, &parent](int index){
            if (index < 0){
                return;
            }
            index = std::min(index, (int)m_ports.size() - 1);
            std::shared_ptr<ControllerDescriptor>& selected = m_ports[index];

            std::shared_ptr<ControllerDescriptor> current = parent.session().descriptor();
            if (*current == *selected){
                return;
            }

            parent.session().set_device(selected);
            refresh_devices(SerialPortPoller::instance().ports());
        }
    );

    SerialPortPoller::instance().add_listener(*this);
}

void SerialPABotBase2_SelectorWidget::refresh_devices(const QList<QSerialPortInfo>& ports){
//    cout << "SerialPABotBase2_SelectorWidget::refresh_devices()" << endl;
//    SerialPortPoller::instance().begin_refresh_now();
//    cout << "Current = " << width() << " x " << height() << endl;
//    cout << "sizeHint = " << sizeHint().width() << " x " << sizeHint().height() << endl;
//    cout << "minimumContentsLength = " << this->minimumContentsLength() << endl;

    m_ports.clear();
    this->clear();

//    cout << "SerialPABotBase_SelectorWidget::refresh_devices()" << endl;


    m_ports.emplace_back(new SerialPABotBase2_Descriptor());
    for (const QSerialPortInfo& port : ports){
        if (filter_serial_port(port)){
            m_ports.emplace_back(
                new SerialPABotBase2_Descriptor(port.portName().toStdString())
            );
        }
    }

//    size_t width = 6;
    int index = -1;
    int c = 0;
    for (const auto& port : m_ports){
        QString display_name = QString::fromStdString(port->display_name());
//        width = std::max<size_t>(width, display_name.size());
        this->addItem(display_name);
        if (*m_parent.session().descriptor() == *m_ports[c]){
            index = c;
        }
        c++;
    }

    if (this->count() > this->maxVisibleItems()){
//        width++;
    }
//    setMinimumContentsLength((int)width);
    setCurrentIndex(index);

    if (index < 0){
        return;
    }

    //  If the program boots up faster than it can read the serial ports, the
    //  controller will fail to connect. Once the serial poller finishes and
    //  pushes a refresh, we return here.
    //  If the port is now valid, but failed to connect before, reset it.
    ControllerSession& session = m_parent.session();
    if (session.connection_status() == ControllerConnection::Status::FAILED_TO_CONNECT){
        session.reset(false);
    }
}


SerialPABotBase2_SelectorWidget::SerialPABotBase2_SelectorWidget(
    QWidget& parent,
    SerialPABotBase2_SelectorSession& session
)
    : SerialPABotBase2_SelectorWidget(static_cast<ControllerSelectorWidget&>(parent), &session.descriptor())
{}


std::unique_ptr<ControllerDescriptorSession> SerialPABotBase2_SelectorSession::make_session(
    const ControllerDescriptor& descriptor
){
    return std::make_unique<SerialPABotBase2_SelectorSession>(descriptor);
}


int SerialPABotBase2_SelectorSession::register_session_factory(){
    register_controller_descriptor_session_factory(
        SerialPABotBase2_Descriptor::INTERFACE_NAME,
        &SerialPABotBase2_SelectorSession::make_session
    );
    return 0;
}
int SerialPABotBase2_SelectorSession::initializer = SerialPABotBase2_SelectorSession::register_session_factory();




}
}
