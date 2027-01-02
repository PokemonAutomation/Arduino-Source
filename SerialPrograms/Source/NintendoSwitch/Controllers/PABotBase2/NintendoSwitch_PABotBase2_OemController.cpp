/*  PABotBase2: OEM Controller (Nintendo Switch 1)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <cmath>
#include "Common/Cpp/ColoredText.h"
#include "Common/PABotBase2/Controllers/PABotBase2_Controller_NS1_OemController.h"
#include "Controllers/SerialPort/SerialPABotBase.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch_PABotBase2_OemController.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{

using namespace std::chrono_literals;



void PABotBase2_OemController::add_message_loggers(PABotBase2::MessageLogger& message_logger){
    using namespace PABotBase2;

    message_logger.add_message<Message_NS1_OemController_Spi>(
        "PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_READ_SPI",
        PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_READ_SPI,
        true,
        [](const Message_NS1_OemController_Spi* message){
            std::string str;
            str += "id = " + std::to_string(message->id);
            str += ", controller_type = " + std::to_string(message->controller_type);
            str += ", address = 0x" + tostr_hex(message->address);
            str += ", bytes = " + std::to_string(message->bytes);
            return str;
        }
    );
    message_logger.add_message_min_length<Message_NS1_OemController_Spi>(
        "PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_WRITE_SPI",
        PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_WRITE_SPI,
        true,
        [](const Message_NS1_OemController_Spi* message){
            std::string str;
            str += "id = " + std::to_string(message->id);
            str += ", controller_type = " + std::to_string(message->controller_type);
            str += ", address = 0x" + tostr_hex(message->address);
            str += ", bytes = " + std::to_string(message->bytes);
            return str;
        }
    );
    message_logger.add_message<MessageHeader>(
        "PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_PLAYER_LIGHTS",
        PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_PLAYER_LIGHTS,
        true,
        [](const MessageHeader* header){
            std::string str;
            str += "id = " + std::to_string(header->id);
            return str;
        }
    );
    message_logger.add_message<Message_u32>(
        "PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_PLAYER_LIGHTS",
        PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_PLAYER_LIGHTS,
        true,
        [](const Message_u32* message){
            std::string str;
            str += "id = " + std::to_string(message->id);
            str += ", lights = 0x" + tostr_hex(message->data);
            return str;
        }
    );
    message_logger.add_message<MessageHeader>(
        "PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_USB_DISALLOWED",
        PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_USB_DISALLOWED,
        true,
        [](const MessageHeader* header){
            std::string str;
            str += "id = " + std::to_string(header->id);
            return str;
        }
    );
    message_logger.add_message<Message_Feedback_NS1_OemController_Rumble>(
        "PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_RUMBLE",
        PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_RUMBLE,
        false,
        [](const Message_Feedback_NS1_OemController_Rumble* message){
            std::string str;
            str += tostr_hexbytes(&message->data, sizeof(OemController_RumbleState));
            return str;
        }
    );
    message_logger.add_message<Message_Command_NS1_OemController_Buttons>(
        "PABB2_MESSAGE_CMD_NS1_OEM_CONTROLLER_BUTTONS",
        PABB2_MESSAGE_CMD_NS1_OEM_CONTROLLER_BUTTONS,
        false,
        [](const Message_Command_NS1_OemController_Buttons* message){
            std::string str;
            str += "id = " + std::to_string(message->id);
            str += ", ms = " + std::to_string(message->milliseconds);
            return str;
        }
    );
    message_logger.add_message<Message_Command_NS1_OemController_FullState>(
        "PABB2_MESSAGE_CMD_NS1_OEM_CONTROLLER_FULL_STATE",
        PABB2_MESSAGE_CMD_NS1_OEM_CONTROLLER_FULL_STATE,
        false,
        [](const Message_Command_NS1_OemController_FullState* message){
            std::string str;
            str += "id = " + std::to_string(message->id);
            str += ", ms = " + std::to_string(message->milliseconds);
            return str;
        }
    );
}



PABotBase2_OemController::PABotBase2_OemController(
    Logger& logger,
    RecursiveThrottler& logging_throttler,
    PABotBase2::Connection& connection,
    ControllerType controller_type,
    std::function<void(double magnitude)> on_rumble
)
    : PABotBase2_Controller(logger, logging_throttler, connection)
    , m_controller_type(controller_type)
    , m_on_rumble(std::move(on_rumble))
    , m_player_number(ControllerPlayerNumber::UNKNOWN)
{
    using namespace PABotBase2;


    switch (controller_type){
    case ControllerType::NintendoSwitch_WiredProController:
    case ControllerType::NintendoSwitch_WiredLeftJoycon:
    case ControllerType::NintendoSwitch_WiredRightJoycon:
        m_performance_class = ControllerPerformanceClass::SerialPABotBase_Wired;
        m_ticksize = 0ms;
        m_cooldown = 8ms;
        m_timing_variation = ConsoleSettings::instance().TIMING_OPTIONS.WIRED;
        break;
    case ControllerType::NintendoSwitch_WirelessProController:
    case ControllerType::NintendoSwitch_WirelessLeftJoycon:
    case ControllerType::NintendoSwitch_WirelessRightJoycon:
        m_performance_class = ControllerPerformanceClass::SerialPABotBase_Wireless;
        m_ticksize = 0ms;
        m_cooldown = 15ms;
        m_timing_variation = ConsoleSettings::instance().TIMING_OPTIONS.WIRELESS;
        break;

    default:
        throw InternalProgramError(&logger, PA_CURRENT_FUNCTION, "Unsupported controller.");
    }


    //  Add controller-specific messages.

    add_message_loggers(connection.message_logger());

    connection.device().add_message_handler(
        PABB2_MESSAGE_OPCODE_CONSOLE_DISCONNECT,
        [this](const MessageHeader* header){
            if (header->message_bytes != sizeof(Message_u32)){
                m_logger.log(
                    "PABB2_MESSAGE_OPCODE_CONSOLE_DISCONNECT: **(invalid size = " + std::to_string(header->message_bytes) + ")**",
                    COLOR_RED
                );
                return;
            }
            const auto* message = (const Message_u32*)header;
            WriteSpinLock lg(m_error_lock);
            switch ((DisconnectReason)message->data){
            case DisconnectReason::HOST_SHUTDOWN:
                m_error_string = "Console turned off.";
                break;
            case DisconnectReason::CONNECTION_REJECTED:
                m_error_string = "Rejected by console. Please re-pair the controller.";
                break;
            default:
                m_error_string = "Disconnected by console.";
            }

        }
    );
    connection.device().add_message_handler(
        PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_USB_DISALLOWED,
        [this](const MessageHeader* header){
            WriteSpinLock lg(m_error_lock);
            m_error_string = "Please enable \"Pro Controller Wired Communication\" in the Switch settings.";
        }
    );
    connection.device().add_message_handler(
        PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_RUMBLE,
        [this](const MessageHeader* header){
            if (header->message_bytes != sizeof(Message_Feedback_NS1_OemController_Rumble)){
                m_logger.log(
                    "PABB2_MESSAGE_INFO_NS1_OEM_CONTROLLER_RUMBLE: **(invalid size = " + std::to_string(header->message_bytes) + ")**",
                    COLOR_RED
                );
                return;
            }
            const auto* message = (const Message_Feedback_NS1_OemController_Rumble*)header;

            RumbleData left = parse_rumble(message->data.left);
            RumbleData right = parse_rumble(message->data.right);

            std::string str;
            std::string str_left = rumble_to_str(left);
            std::string str_right = rumble_to_str(right);
            if (!str_left.empty()){
                if (!str.empty()){
                    str += ", ";
                }
                str += "Left = ";
                str += str_left;
            }
            if (!str_right.empty()){
                if (!str.empty()){
                    str += " - ";
                }
                str += "Right = ";
                str += str_right;
            }

            double energy =
                left.lo_amp * left.lo_freq * left.lo_freq +
                left.hi_amp * left.hi_freq * left.hi_freq +
                right.lo_amp * right.lo_freq * right.lo_freq +
                right.hi_amp * right.hi_freq * right.hi_freq;

            double magnitude = std::log10(energy + 1);

            if (m_on_rumble){
                m_on_rumble(magnitude);
            }

            if (str.empty()){
                return;
            }

            m_logger.log("Rumble: " + str + " - Magnitude = " + tostr_fixed(magnitude, 3), COLOR_ORANGE);
        }
    );



    m_status_thread.reset(new ControllerStatusThread(
        connection, *this
    ));
}
PABotBase2_OemController::~PABotBase2_OemController(){
    stop();
}
void PABotBase2_OemController::stop(){
    m_status_thread.reset();
}


bool PABotBase2_OemController::run_preconnect_configure(
    Logger& logger,
    PABotBase2::Connection& connection,
    ControllerType controller_type
){
    using namespace PABotBase2;

    add_message_loggers(connection.message_logger());

    WallClock deadline = current_time() + std::chrono::milliseconds(100);

    uint8_t controller_mac_address[6] = {};
    {
        Message_u32 request;
        request.message_bytes = sizeof(request);
        request.opcode = PABB2_MESSAGE_OPCODE_CONTROLLER_MAC_ADDRESS;
        request.data = SerialPABotBase::controller_type_to_id(controller_type);
        std::optional<uint8_t> id = connection.device().try_send_request_with_response(
            request,
            deadline
        );
        if (!id.has_value()){
            return false;
        }
        std::string response = connection.device().wait_for_request_response(
            id.value(),
            deadline
        );
        if (response.size() == sizeof(MessageHeader) + sizeof(controller_mac_address)){
            memcpy(
                controller_mac_address,
                response.data() + sizeof(MessageHeader),
                sizeof(controller_mac_address)
            );
            logger.log("Controller MAC Address: " + tostr_hexbytes(controller_mac_address, sizeof(controller_mac_address)));
        }else if (response.empty()){
            logger.log(
                "Timed out waiting for response to PABB2_MESSAGE_OPCODE_PAIRED_MAC_ADDRESS.",
                COLOR_RED
            );
            return false;
        }else{
            logger.log(
                "Invalid response size to PABB2_MESSAGE_OPCODE_PAIRED_MAC_ADDRESS: body = " + std::to_string(response.size()),
                COLOR_RED
            );
            return false;
        }
    }

    PABB_NintendoSwitch_ControllerColors colors{};
    {
        ConsoleSettings& settings = ConsoleSettings::instance();
        switch (controller_type){
        case ControllerType::NintendoSwitch_WiredProController:
        case ControllerType::NintendoSwitch_WirelessProController:{
            ProControllerProfile profile = settings.PROCON_SETTINGS.get_or_make_profile(
                controller_mac_address,
                ""
            );
            {
                Color color(profile.body_color);
                colors.body[0] = color.red();
                colors.body[1] = color.green();
                colors.body[2] = color.blue();
            }
            {
                Color color(profile.button_color);
                colors.buttons[0] = color.red();
                colors.buttons[1] = color.green();
                colors.buttons[2] = color.blue();
            }
            {
                Color color(profile.left_grip);
                colors.left_grip[0] = color.red();
                colors.left_grip[1] = color.green();
                colors.left_grip[2] = color.blue();
            }
            {
                Color color(profile.right_grip);
                colors.right_grip[0] = color.red();
                colors.right_grip[1] = color.green();
                colors.right_grip[2] = color.blue();
            }
            break;
        }
        case ControllerType::NintendoSwitch_WiredLeftJoycon:
        case ControllerType::NintendoSwitch_WirelessLeftJoycon:{
            JoyconProfile profile = settings.LEFT_JOYCON_SETTINGS.get_or_make_profile(
                controller_mac_address,
                ""
            );
            {
                Color color(profile.body_color);
                colors.body[0] = color.red();
                colors.body[1] = color.green();
                colors.body[2] = color.blue();
            }
            {
                Color color(profile.button_color);
                colors.buttons[0] = color.red();
                colors.buttons[1] = color.green();
                colors.buttons[2] = color.blue();
            }
            break;
        }
        case ControllerType::NintendoSwitch_WiredRightJoycon:
        case ControllerType::NintendoSwitch_WirelessRightJoycon:{
            JoyconProfile profile = settings.RIGHT_JOYCON_SETTINGS.get_or_make_profile(
                controller_mac_address,
                ""
            );
            {
                Color color(profile.body_color);
                colors.body[0] = color.red();
                colors.body[1] = color.green();
                colors.body[2] = color.blue();
            }
            {
                Color color(profile.button_color);
                colors.buttons[0] = color.red();
                colors.buttons[1] = color.green();
                colors.buttons[2] = color.blue();
            }
            break;
        }
        default:
            break;
        }
    }

#pragma pack(push, 1)
    struct Message{
        Message_NS1_OemController_Spi request;
        PABB_NintendoSwitch_ControllerColors colors;
    };
#pragma pack(pop)
    Message message{};
    message.colors = colors;


    message.request.message_bytes = sizeof(message);
    message.request.opcode = PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_WRITE_SPI;
    message.request.controller_type = SerialPABotBase::controller_type_to_id(controller_type);
    message.request.address = 0x00006050;
    message.request.bytes = sizeof(PABB_NintendoSwitch_ControllerColors);

    connection.message_logger().log_send(logger, true, &message.request);

    return connection.device().connection().reliable_send_all_or_nothing(
        nullptr,
        &message,
        sizeof(Message),
        deadline
    );
}



ControllerPlayerNumber PABotBase2_OemController::get_player_number(Cancellable& cancellable){
    update_status(cancellable);
    return m_player_number.load(std::memory_order_relaxed);
}



Button PABotBase2_OemController::populate_report_buttons(
    OemController_State0x30_Buttons& buttons,
    const SwitchControllerState& controller_state
){
    //  https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering/blob/master/bluetooth_hid_notes.md

    Button all_buttons = BUTTON_NONE;
    for (size_t c = 0; c < TOTAL_BUTTONS; c++){
        Button button = (Button)((ButtonFlagType)1 << c);
        if (!(controller_state.buttons & button)){
            continue;
        }

        all_buttons |= button;
        switch (button){
        //  Right
        case BUTTON_Y:          buttons.button3 |= 1 << 0; break;
        case BUTTON_X:          buttons.button3 |= 1 << 1; break;
        case BUTTON_B:          buttons.button3 |= 1 << 2; break;
        case BUTTON_A:          buttons.button3 |= 1 << 3; break;
        case BUTTON_RIGHT_SR:   buttons.button3 |= 1 << 4; break;
        case BUTTON_RIGHT_SL:   buttons.button3 |= 1 << 5; break;
        case BUTTON_R:          buttons.button3 |= 1 << 6; break;
        case BUTTON_ZR:         buttons.button3 |= 1 << 7; break;

        //  Shared
        case BUTTON_MINUS:      buttons.button4 |= 1 << 0; break;
        case BUTTON_PLUS:       buttons.button4 |= 1 << 1; break;
        case BUTTON_RCLICK:     buttons.button4 |= 1 << 2; break;
        case BUTTON_LCLICK:     buttons.button4 |= 1 << 3; break;
        case BUTTON_HOME:       buttons.button4 |= 1 << 4; break;
        case BUTTON_CAPTURE:    buttons.button4 |= 1 << 5; break;

        //  Left
        case BUTTON_DOWN:       buttons.button5 |= 1 << 0; break;
        case BUTTON_UP:         buttons.button5 |= 1 << 1; break;
        case BUTTON_RIGHT:      buttons.button5 |= 1 << 2; break;
        case BUTTON_LEFT:       buttons.button5 |= 1 << 3; break;
        case BUTTON_LEFT_SR:    buttons.button5 |= 1 << 4; break;
        case BUTTON_LEFT_SL:    buttons.button5 |= 1 << 5; break;
        case BUTTON_L:          buttons.button5 |= 1 << 6; break;
        case BUTTON_ZL:         buttons.button5 |= 1 << 7; break;

        default:;
        }
    }
    return all_buttons;
}
bool PABotBase2_OemController::populate_report_gyro(
    OemController_State0x30_Gyro& gyro,
    const SwitchControllerState& controller_state
){
    gyro.accel_x = controller_state.gyro[0];
    gyro.accel_y = controller_state.gyro[1];
    gyro.accel_z = controller_state.gyro[2];
    gyro.rotation_x = controller_state.gyro[3];
    gyro.rotation_y = controller_state.gyro[4];
    gyro.rotation_z = controller_state.gyro[5];

    bool gyro_active = false;
    gyro_active |= gyro.accel_x != 0;
    gyro_active |= gyro.accel_y != 0;
    gyro_active |= gyro.accel_z != 0;
    gyro_active |= gyro.rotation_x != 0;
    gyro_active |= gyro.rotation_y != 0;
    gyro_active |= gyro.rotation_z != 0;
//    cout << "gyro_active = " << gyro_active << endl;
    return gyro_active;
}


void PABotBase2_OemController::issue_report(
    Cancellable* cancellable,
    WallDuration duration,
    const OemController_State0x30_Buttons& buttons
){
    //  We will not do any throttling or timing adjustments here. We'll defer
    //  to the microcontroller to do that for us.

    //  Divide the controller state into smaller chunks of 65535 milliseconds.
    Milliseconds time_left = std::chrono::duration_cast<Milliseconds>(duration);

    PABotBase2::Message_Command_NS1_OemController_Buttons request;
    request.message_bytes = sizeof(request);
    request.opcode = PABB2_MESSAGE_CMD_NS1_OEM_CONTROLLER_BUTTONS;
    request.buttons = buttons;

    while (time_left > Milliseconds::zero()){
        Milliseconds current = std::min(time_left, 65535ms);
        request.milliseconds = (uint16_t)current.count();
        m_connection.device().command_queue().send_command(cancellable, request);
        time_left -= current;
    }
}
void PABotBase2_OemController::issue_report(
    Cancellable* cancellable,
    WallDuration duration,
    const OemController_State0x30_Buttons& buttons,
    const OemController_State0x30_Gyro& gyro
){
    //  TODO: For now we duplicate the gyro data to all 3 5ms segments.
    OemController_State0x30_GyroX3 gyro3{
        gyro, gyro, gyro
    };

#if 0
    //  Perturb results to show the Switch that they are not stuck.
    if (gyro3.time1.accel_x > 0){
        gyro3.time0.accel_x--;
        gyro3.time2.accel_x--;
    }else if (gyro3.time1.accel_x < 0){
        gyro3.time0.accel_x++;
        gyro3.time2.accel_x++;
    }else{
        gyro3.time0.accel_x--;
        gyro3.time2.accel_x++;
    }
    if (gyro3.time1.accel_y > 0){
        gyro3.time0.accel_y--;
        gyro3.time2.accel_y--;
    }else if (gyro3.time1.accel_y < 0){
        gyro3.time0.accel_y++;
        gyro3.time2.accel_y++;
    }else{
        gyro3.time0.accel_y--;
        gyro3.time2.accel_y++;
    }
    if (gyro3.time1.accel_z > 0){
        gyro3.time0.accel_z--;
        gyro3.time2.accel_z--;
    }else if (gyro3.time1.accel_z < 0){
        gyro3.time0.accel_z++;
        gyro3.time2.accel_z++;
    }else{
        gyro3.time0.accel_z--;
        gyro3.time2.accel_z++;
    }
#endif

    //  We will not do any throttling or timing adjustments here. We'll defer
    //  to the microcontroller to do that for us.

    //  Divide the controller state into smaller chunks of 65535 milliseconds.
    Milliseconds time_left = std::chrono::duration_cast<Milliseconds>(duration);

    PABotBase2::Message_Command_NS1_OemController_FullState request;
    request.message_bytes = sizeof(request);
    request.opcode = PABB2_MESSAGE_CMD_NS1_OEM_CONTROLLER_FULL_STATE;
    request.state.buttons = buttons;
    request.state.gyro = gyro3;

    while (time_left > Milliseconds::zero()){
        Milliseconds current = std::min(time_left, 65535ms);
        request.milliseconds = (uint16_t)current.count();
        m_connection.device().command_queue().send_command(cancellable, request);
        time_left -= current;
    }
}


void PABotBase2_OemController::update_status(Cancellable& cancellable){
    using namespace PABotBase2;

//    cout << m_connection.device().dump_pending_requests() << endl;

    if (m_color_html.empty()){
        try{
            m_logger.log("Reading Controller Colors...");

            using ControllerColors = PABB_NintendoSwitch_ControllerColors;

            Message_NS1_OemController_Spi message;
            message.message_bytes = sizeof(Message_NS1_OemController_Spi);
            message.opcode = PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_READ_SPI;
            message.controller_type = SerialPABotBase::controller_type_to_id(m_controller_type);
            message.address = 0x00006050;
            message.bytes = sizeof(ControllerColors);

            uint8_t id = m_connection.device().send_request_with_response(message);
            std::string response = m_connection.device().wait_for_request_response(id);

            ControllerColors colors{};
            if (response.size() == sizeof(MessageHeader) + sizeof(ControllerColors)){
                memcpy(&colors, response.data() + sizeof(MessageHeader), sizeof(ControllerColors));
            }else{
                m_logger.log(
                    "Invalid response size to PABB2_MESSAGE_REQ_NS1_OEM_CONTROLLER_READ_SPI: body = " + std::to_string(response.size()),
                    COLOR_RED
                );
//                m_handle.set_status_line1("Error: See log for more information.", COLOR_RED);
                return;
            }
            m_logger.log("Reading Controller Colors... Done");

            switch (m_controller_type){
            case ControllerType::NintendoSwitch_WiredProController:
            case ControllerType::NintendoSwitch_WirelessProController:{
                Color left(colors.left_grip[0], colors.left_grip[1], colors.left_grip[2]);
                Color body(colors.body[0], colors.body[1], colors.body[2]);
                Color right(colors.right_grip[0], colors.right_grip[1], colors.right_grip[2]);
                m_color_html += html_color_text("&#x2b24;", left);
                m_color_html += " " + html_color_text("&#x2b24;", body);
                m_color_html += " " + html_color_text("&#x2b24;", right);
                break;
            }
            case ControllerType::NintendoSwitch_WiredLeftJoycon:
            case ControllerType::NintendoSwitch_WiredRightJoycon:
            case ControllerType::NintendoSwitch_WirelessLeftJoycon:
            case ControllerType::NintendoSwitch_WirelessRightJoycon:{
                Color body(colors.body[0], colors.body[1], colors.body[2]);
                m_color_html = html_color_text("&#x2b24;", body);
                break;
            }
            default:;
            }

        }catch (Exception& e){
            e.log(m_logger);
            throw;
        }
    }

    std::string str;
    str += m_color_html + " - ";


    PABotBase2::MessageHeader request;
    request.message_bytes = sizeof(request);
    request.opcode = PABB2_MESSAGE_OPCODE_REQUEST_STATUS;
    uint8_t id = m_connection.device().send_request_with_response(request);
    std::string response = m_connection.device().wait_for_request_response_min_size<
        PABotBase2::Message_u32, PABB2_MESSAGE_OPCODE_RET_U32_DATA
    >(id);

    const PABotBase2::Message_u32* header = (const PABotBase2::Message_u32*)response.data();

    switch (header->data){
    case PABB_CID_NintendoSwitch_WiredProController:
    case PABB_CID_NintendoSwitch_WiredLeftJoycon:
    case PABB_CID_NintendoSwitch_WiredRightJoycon:
    case PABB_CID_NintendoSwitch_WirelessProController:
    case PABB_CID_NintendoSwitch_WirelessLeftJoycon:
    case PABB_CID_NintendoSwitch_WirelessRightJoycon:
        break;
    default:
        WriteSpinLock lg(m_error_lock);
        if (m_error_string.empty()){
            m_connection.set_status_line1("");
        }else{
            m_connection.set_status_line1(m_error_string, COLOR_RED);
        }
        return;
    }

    constexpr size_t EXPECTED_SIZE = sizeof(PABotBase2::Message_u32) + sizeof(OemController_Status);
    if (response.size() != EXPECTED_SIZE){
        throw SerialProtocolException(
            m_logger, PA_CURRENT_FUNCTION,
            "Received Incorrect Response Size: Expected = " + std::to_string(EXPECTED_SIZE) +
            ", Actual = " + std::to_string(response.size())
        );
    }

    const OemController_Status& status = *(const OemController_Status*)(header + 1);

    str += "Paired: ";
    if (status.status & 4){
        str += html_color_text(
            tostr_hex_padded(2, status.paired_mac_address[4]) + ":" +
            tostr_hex_padded(2, status.paired_mac_address[5]),
            theme_friendly_darkblue()
        );
    }else{
        str += html_color_text("No", COLOR_RED);
    }

    bool status_ready = status.status & 2;
    if (status_ready){
        uint8_t byte = status.player_lights;
        byte = (byte | (byte >> 4)) & 0x0f;
        str += " - Connected: ";
        for (int c = 0; c < 4; c++){
            str += html_color_text("\u258d", byte & (1 << c) ? COLOR_GREEN : COLOR_BLACK);
        }
        ControllerPlayerNumber player = ControllerPlayerNumber::UNKNOWN;
        switch (byte){
        case 0b0000: player = ControllerPlayerNumber::DISCONNECTED; break;
        case 0b0001: player = ControllerPlayerNumber::PLAYER1; break;
        case 0b0011: player = ControllerPlayerNumber::PLAYER2; break;
        case 0b0111: player = ControllerPlayerNumber::PLAYER3; break;
        case 0b1111: player = ControllerPlayerNumber::PLAYER4; break;
        case 0b1001: player = ControllerPlayerNumber::PLAYER5; break;
        case 0b0101: player = ControllerPlayerNumber::PLAYER6; break;
        case 0b1101: player = ControllerPlayerNumber::PLAYER7; break;
        case 0b0110: player = ControllerPlayerNumber::PLAYER8; break;
        }
        m_player_number.store(player, std::memory_order_relaxed);
    }else{
        str += " - Connected: " + (status_ready
            ? html_color_text("Yes", theme_friendly_darkblue())
            : html_color_text("No", COLOR_RED)
        );
    }

    WriteSpinLock lg(m_error_lock);
    if (m_error_string.empty()){
        m_connection.set_status_line1(str);
    }else{
        m_connection.set_status_line1(m_error_string, COLOR_RED);
    }
}
void PABotBase2_OemController::stop_with_error(std::string message){
    PABotBase2_Controller::stop_with_error(std::move(message));
}




double PABotBase2_OemController::rumble_index_to_amp(uint8_t index){
    if (index < 16){
        const double TABLE[] = {
            0,
            0.007843,
            0.011823,
            0.014061,
            0.01672,
            0.019885,
            0.023648,
            0.028123,
            0.033442,
            0.039771,
            0.047296,
            0.056246,
            0.066886,
            0.079542,
            0.094592,
            0.112491,
        };
        return TABLE[index];
    }else if (16 <= index && index < 32){
        return std::pow(2, index * (1. / 16)) / 17;
    }else{
        return std::pow(2, index * (1. / 32)) / 8.7;
    }
}
double PABotBase2_OemController::rumble_index_to_freq(double index){
    double x = index + 64;
    x *= (1. / 32);
    return 10 * std::pow(2, x);
}
PABotBase2_OemController::RumbleData PABotBase2_OemController::parse_rumble(const uint8_t data[4]){
    uint8_t lo_freq_i = data[2] & 0x7f;
    uint16_t hi_freq_i = data[0] | ((uint16_t)(data[1] & 1) << 8);
    uint8_t hi_amp_i = (uint8_t)data[1] >> 1;
    uint16_t lo_amp_i = ((uint16_t)data[3] << 1) | ((uint8_t)data[2] >> 7);
    lo_amp_i = std::max<uint16_t>(lo_amp_i, 0x80);
    lo_amp_i -= 0x80;

    return RumbleData{
        rumble_index_to_freq(lo_freq_i),
        rumble_index_to_amp((uint8_t)lo_amp_i),
        rumble_index_to_freq(hi_freq_i * 0.25 + 32),
        rumble_index_to_amp(hi_amp_i)
    };

#if 0
    std::cout
              << ", lo_freq_i = " << (unsigned)lo_freq_i
              << ", lo_amp_i = " << lo_amp_i
              << ", hi_freq_i = " << hi_freq_i
              << ", hi_amp_i = " << (unsigned)hi_amp_i
              << ", lo_freq = " << lo_freq
              << ", lo_amp = " << lo_amp
              << ", hi_freq = " << hi_freq
              << ", hi_amp = " << hi_amp
              << std::endl;
#endif
}
std::string PABotBase2_OemController::rumble_to_str(const RumbleData& data){
    std::string ret;
    if (data.lo_amp != 0){
        ret += "[";
        ret += tostr_fixed(data.lo_amp, 3) + " x ";
        ret += tostr_fixed(data.lo_freq, 0) + "Hz";
        ret += "]";
    }
    if (data.hi_amp != 0){
        ret += "[";
        ret += tostr_fixed(data.hi_amp, 3) + " x ";
        ret += tostr_fixed(data.hi_freq, 0) + "Hz";
        ret += "]";
    }
    return ret;
}






}
}
