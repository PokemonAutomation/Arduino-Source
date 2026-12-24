/*  Console System Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/ColoredText.h"
#include "Common/Cpp/EarlyShutdown.h"
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Containers/FixedLimitVector.tpp"
#include "CommonFramework/VideoPipeline/Stats/MemoryUtilizationStats.h"
#include "CommonFramework/VideoPipeline/Stats/CpuUtilizationStats.h"
#include "CommonFramework/VideoPipeline/Stats/ThreadUtilizationStats.h"
#include "Integrations/ProgramTracker.h"
#include "ConsoleSystemSession.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace GameConsole{


bool ConsoleSystemSession::try_shutdown() noexcept{
    bool success = true;

    global_input_remove_listener(*this);

    m_video.remove_state_listener(m_history);
    m_video.remove_state_listener(m_history);
    m_audio.remove_working_stream_listener(m_history);
    m_audio.remove_state_listener(m_history);

    m_overlay.remove_stat(*m_main_thread_utilization);
    m_overlay.remove_stat(*m_cpu_utilization);
    m_overlay.remove_stat(m_memory_usage->m_process);
    m_overlay.remove_stat(m_memory_usage->m_system);

    success &= m_video.try_shutdown();

    return success;
}
ConsoleSystemSession::~ConsoleSystemSession(){
    ProgramTracker::instance().remove_console(m_console_tracking_id);
    blocking_shutdown(
        m_logger,
        "ConsoleSystemSession",
        [this]{ return ConsoleSystemSession::try_shutdown(); }
    );
    if (m_owns_option){
        delete m_option;
    }
}
ConsoleSystemSession::ConsoleSystemSession(
    std::unique_ptr<ConsoleSystemOption> option,
    bool allow_commands_while_locked,
    size_t console_number,
    uint64_t panel_tracking_id,
    std::unique_ptr<ConfigOption> extra_option
)
    : m_allow_commands_while_locked(allow_commands_while_locked)
    , m_console_number(console_number)
    , m_logger(global_logger_raw(), "Console " + std::to_string(console_number))
    , m_option(option.release())
    , m_owns_option(true)
    , m_extra_option(std::move(extra_option))
    , m_video(m_logger, m_option->m_video)
    , m_audio(m_logger, m_option->m_audio)
    , m_overlay(m_logger, m_option->m_overlay)
    , m_controllers(m_option->m_controllers.size())
    , m_history(m_logger)
    , m_memory_usage(new MemoryUtilizationStats())
    , m_cpu_utilization(new CpuUtilizationStat())
    , m_main_thread_utilization(new ThreadUtilizationStat(current_thread_handle(), "Main Qt Thread:"))
{
    if (m_option->m_controllers.size() == 1){
        m_controllers.emplace_back(m_logger, m_option->m_controllers[0]);
    }else{
        for (ControllerOption& controller : m_option->m_controllers){
            m_controllers.emplace_back(m_logger, m_controllers.size(), controller);
        }
    }

    update_status();
    m_history.set_audio_session(m_audio);
    m_history.start(
        m_audio.input_choice(),
        m_video.current_source() != nullptr
    );

    try{
        m_overlay.add_stat(m_memory_usage->m_system);
        m_overlay.add_stat(m_memory_usage->m_process);
        m_overlay.add_stat(*m_cpu_utilization);
        m_overlay.add_stat(*m_main_thread_utilization);

        m_audio.add_state_listener(m_history);
        m_video.add_state_listener(m_history);
        m_video.add_frame_listener(m_history);

        m_overlay.add_hid_listener(*this);
    }catch (...){
        ConsoleSystemSession::try_shutdown();
        throw;
    }

    m_console_tracking_id = ProgramTracker::instance().add_console(panel_tracking_id, *this);
}


ConsoleSystemSession::ConsoleSystemSession(
    ConsoleSystemOption& option,
    bool allow_commands_while_locked,
    size_t console_number,
    uint64_t panel_tracking_id,
    std::unique_ptr<ConfigOption> extra_option
)
    : m_allow_commands_while_locked(allow_commands_while_locked)
    , m_console_number(console_number)
    , m_logger(global_logger_raw(), "Console " + std::to_string(console_number))
    , m_option(&option)
    , m_owns_option(false)
    , m_extra_option(std::move(extra_option))
    , m_video(m_logger, m_option->m_video)
    , m_audio(m_logger, m_option->m_audio)
    , m_overlay(m_logger, m_option->m_overlay)
    , m_controllers(m_option->m_controllers.size())
    , m_history(m_logger)
    , m_memory_usage(new MemoryUtilizationStats())
    , m_cpu_utilization(new CpuUtilizationStat())
    , m_main_thread_utilization(new ThreadUtilizationStat(current_thread_handle(), "Main Qt Thread:"))
{
    if (m_option->m_controllers.size() == 1){
        m_controllers.emplace_back(m_logger, m_option->m_controllers[0]);
    }else{
        for (ControllerOption& controller : m_option->m_controllers){
            m_controllers.emplace_back(m_logger, m_controllers.size(), controller);
        }
    }

    update_status();
    m_history.set_audio_session(m_audio);
    m_history.start(
        m_audio.input_choice(),
        m_video.current_source() != nullptr
    );

    try{
        m_overlay.add_stat(m_memory_usage->m_system);
        m_overlay.add_stat(m_memory_usage->m_process);
        m_overlay.add_stat(*m_cpu_utilization);
        m_overlay.add_stat(*m_main_thread_utilization);

        m_audio.add_state_listener(m_history);
        m_video.add_state_listener(m_history);
        m_video.add_frame_listener(m_history);

        m_overlay.add_hid_listener(*this);
    }catch (...){
        ConsoleSystemSession::try_shutdown();
        throw;
    }

    m_console_tracking_id = ProgramTracker::instance().add_console(panel_tracking_id, *this);
}


std::string ConsoleSystemSession::status() const{
    std::lock_guard<Mutex> lg(m_lock);
    return m_status_text;
}


JsonValue ConsoleSystemSession::to_json() const{
    std::lock_guard<Mutex> lg(m_lock);
    JsonValue ret = m_option->to_json();
    if (m_extra_option){
        ret.to_object_throw()[ConsoleSystemOption::JSON_EXTRA_OPTION] = m_extra_option->to_json();
    }
    return ret;
}
void ConsoleSystemSession::load_json(const JsonValue& json){
    std::lock_guard<Mutex> lg(m_lock);

    m_option->load_json(json);
    m_video.load(m_option->m_video);
    m_audio.load(m_option->m_audio);
    m_overlay.load(m_option->m_overlay);
    if (m_extra_option){
        m_extra_option->load_json(m_option->m_extra_option_config);
    }

    size_t c = 0;

    size_t stop = m_option->m_controllers.size();
    for (; c < stop; c++){
        m_controllers[c].session.load(m_option->m_controllers[c]);
    }
}


void ConsoleSystemSession::lock_controllers(std::string reason){
    std::string status;
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_lock_controllers_reason = std::move(reason);
        for (ControllerEntry& controller : m_controllers){
            controller.session.set_options_locked(true);
        }
        status = update_status();
    }
    m_listeners.run_method(&Listener::on_lock_controllers);
    m_listeners.run_method(&Listener::on_input_status_change, status);
}
void ConsoleSystemSession::unlock_controllers(){
    std::string status;
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_lock_controllers_reason.clear();
        global_input_clear_state();
        for (ControllerEntry& controller : m_controllers){
            controller.session.set_options_locked(false);
        }
        status = update_status();
    }
    m_listeners.run_method(&Listener::on_unlock_controllers);
    m_listeners.run_method(&Listener::on_input_status_change, status);
}
void ConsoleSystemSession::save_history(const std::string& filename){
    m_history.save(filename);
}


std::string ConsoleSystemSession::update_status(){
    //  Must call under the lock.

    //  No controllers are ready.
    bool ok = false;
    for (ControllerEntry& controller : m_controllers){
        if (controller.session.ready()){
            ok = true;
            break;
        }
    }
    if (!ok){
        m_status_text = "Controller input: " + html_color_text("&#x2b24;", COLOR_RED);
        return m_status_text;
    }

    //  Controllers are locked. (program is probably running)
    if (!m_lock_controllers_reason.empty() && !allow_commands_while_locked()){
        m_status_text = "Controller input: " + html_color_text("&#x2b24;", COLOR_PURPLE);
        return m_status_text;
    }

    //  Not focused.
    if (!m_focused){
        m_status_text = "Controller input: " + html_color_text("&#x2b24;", COLOR_ORANGE);
        return m_status_text;
    }

    //  Ready.
    m_status_text = "Controller input: " + html_color_text("&#x2b24;", COLOR_DARKGREEN);
    return m_status_text;
}
void ConsoleSystemSession::on_focus_in(){
//    cout << "ConsoleSystemSession::on_focus_in()" << endl;
    std::string status;
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (m_focused){
            return;
        }
        m_focused = true;

        global_input_add_listener(*this);
        status = update_status();
    }
    m_listeners.run_method(&Listener::on_input_status_change, status);
}
void ConsoleSystemSession::on_focus_out(){
//    cout << "ConsoleSystemSession::on_focus_out()" << endl;
    std::string status;
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (!m_focused){
            return;
        }
        m_focused = false;
        if (!m_lock_controllers_reason.empty() && !allow_commands_while_locked()){
            return;
        }

        global_input_clear_state();
        global_input_remove_listener(*this);

        for (ControllerEntry& controller : m_controllers){
            std::string error = controller.session.try_run<AbstractController>([](AbstractController& controller){
                controller.cancel_all_commands();
            });
            if (!error.empty()){
                controller.session.logger().log(error, COLOR_RED);
            }
        }

        status = update_status();
    }
    m_listeners.run_method(&Listener::on_input_status_change, status);
}
void ConsoleSystemSession::run_controller_input(ControllerInputState& state){
    std::lock_guard<Mutex> lg(m_lock);
    if (!m_focused){
        m_logger.log("Controller Input Suppressed: Not in focus.", COLOR_RED);
        return;
    }
    if (!m_lock_controllers_reason.empty() && !allow_commands_while_locked()){
        m_logger.log("Controller Input Suppressed: " + m_lock_controllers_reason, COLOR_RED);
        return;
    }

//    cout << "ConsoleSystemSession::run_controller_input()" << endl;
    for (ControllerEntry& controller : m_controllers){
        std::string error = controller.session.try_run<AbstractController>([&](AbstractController& controller){
            controller.run_controller_input(state);
        });
        if (!error.empty()){
            controller.session.logger().log("Controller Input Failed: " + error, COLOR_RED);
        }
    }
}






}
}
