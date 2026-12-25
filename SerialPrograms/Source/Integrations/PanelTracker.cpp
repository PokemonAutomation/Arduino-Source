/*  Panel Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <cstdint>
#include <limits>
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "Controllers/ControllerSession.h"
#include "PanelTracker.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{

using namespace std::chrono_literals;

namespace {

constexpr auto MAX_ID = std::numeric_limits<std::uint64_t>::max();

}


PanelTracker::PanelTracker()
    : m_logger(global_logger_raw(), "PanelTracker")
{}
PanelTracker& PanelTracker::instance(){
    static PanelTracker obj;
    return obj;
}



std::vector<uint64_t> PanelTracker::panel_console_ids(uint64_t panel_id) const{
    std::vector<uint64_t> console_ids;
    for (const auto& [console_id, console] : m_consoles){
        if (console.second == panel_id){
            console_ids.emplace_back(console_id);
        }
    }
    return console_ids;
}


std::map<uint64_t, PanelTrackingState> PanelTracker::all_panels(){
    std::lock_guard<Mutex> lg(m_lock);
    std::map<uint64_t, PanelTrackingState> panels;
    for (const auto& [panel_id, panel] : m_panels){
        PanelTrackingState& state = panels[panel_id];
        state.name = panel.name;
        state.console_ids = panel_console_ids(panel_id);
        if (panel.program != nullptr){
            state.has_program = true;
            state.last_state_change = panel.program->last_state_change();
            state.state = panel.program->current_state();
            state.stats = panel.program->current_stats();
        }
    }
    return panels;
}
std::map<uint64_t, PanelTrackingState> PanelTracker::all_programs(){
    std::map<uint64_t, PanelTrackingState> programs = all_panels();
    std::erase_if(programs, [](const auto& item){ return !item.second.has_program; });
    return programs;
}

std::string PanelTracker::make_header(const std::string& function_name, uint64_t id){
    if (id == MAX_ID){
        return function_name + "()";
    }
    return function_name + "(ID = " + std::to_string(id) + ")";
}
TrackableProgram* PanelTracker::get_program(
    std::string& error,
    const std::string& error_header,
    uint64_t panel_id
){
    size_t program_count = 0;
    TrackableProgram* program = nullptr;
    for (const auto& [pid, panel] : m_panels){
        if (panel.program == nullptr){
            continue;
        }
        program_count++;
        if (pid == MAX_ID || pid == panel_id){
            program = panel.program;
        }
    }
    if (program_count == 0){
        error = error_header + ": No programs found.";
    }else if (panel_id == MAX_ID && program_count > 1){
        error = error_header + ": Multiple programs found. Please specify an ID.";
    }else if (program == nullptr){
        error = error_header + ": ID not found.";
    }else{
        return program;
    }
    m_logger.log(error, COLOR_RED);
    return nullptr;
}
TrackableConsole* PanelTracker::get_console(
    std::string& error,
    const std::string& error_header,
    uint64_t console_id
){
    auto iter = m_consoles.end();
    if (m_consoles.empty()){
        error = error_header + ": No consoles found.";
        m_logger.log(error, COLOR_RED);
        return nullptr;
    }else if (console_id != MAX_ID){
        iter = m_consoles.find(console_id);
    }else if (m_consoles.size() == 1){
        iter = m_consoles.begin();
    }else{
        error = error_header + ": Multiple consoles found. Please specify an ID.";
        m_logger.log(error, COLOR_RED);
        return nullptr;
    }
    if (iter == m_consoles.end()){
        error = error_header + ": ID not found.";
        m_logger.log(error, COLOR_RED);
        return nullptr;
    }

    return iter->second.first;
}
ControllerSession* PanelTracker::get_controller(
    std::string& error,
    const std::string& error_header,
    uint64_t console_id,
    uint64_t controller_index
){
    TrackableConsole* console = get_console(error, error_header, console_id);
    if (console == nullptr){
        return nullptr;
    }
    if (controller_index >= console->controllers()){
        error = "reset_serial(" + std::to_string(console_id) + ") - Index out of bounds.";
        m_logger.log(error, COLOR_RED);
        return nullptr;
    }
    return &console->controller(controller_index);
}

std::string PanelTracker::grab_screenshot(uint64_t console_id, std::shared_ptr<const ImageRGB32>& image){
    std::string header = make_header("grab_screenshot", console_id);
    std::lock_guard<Mutex> lg(m_lock);
    std::string error;
    TrackableConsole* console = get_console(error, header, console_id);
    if (console == nullptr){
        return error;
    }
    VideoSnapshot snapshot = console->video_feed().snapshot();
    image = std::move(snapshot.frame);
    return "";
}
std::string PanelTracker::reset_camera(uint64_t console_id){
    std::string header = make_header("reset_camera", console_id);
    std::lock_guard<Mutex> lg(m_lock);
    std::string error;
    TrackableConsole* console = get_console(error, header, console_id);
    if (console == nullptr){
        return error;
    }
    console->video_feed().reset();
    return "";
}
std::string PanelTracker::reset_controller(uint64_t console_id, uint64_t controller_index){
    std::string header = make_header("reset_controller", console_id);
    std::lock_guard<Mutex> lg(m_lock);
    std::string error;
    ControllerSession* controller = get_controller(error, header, console_id, controller_index);
    if (controller == nullptr){
        return error;
    }
    error = controller->reset(false);
    return error.empty() ? "Controller was reset." : error;
}
std::string PanelTracker::start_program(uint64_t panel_id){
    std::string header = make_header("start_program", panel_id);
    std::lock_guard<Mutex> lg(m_lock);
    std::string error;
    TrackableProgram* program = get_program(error, header, panel_id);
    if (program == nullptr){
        return error;
    }
    program->async_start();
    return "";
}
std::string PanelTracker::stop_program(uint64_t panel_id){
    std::string header = make_header("stop_program", panel_id);
    std::lock_guard<Mutex> lg(m_lock);
    std::string error;
    TrackableProgram* program = get_program(error, header, panel_id);
    if (program == nullptr){
        return error;
    }
    program->async_stop();
    return "";
}
std::string PanelTracker::get_config(uint64_t panel_id, std::string& config){
    std::string header = make_header("get_config", panel_id);

    TrackablePanel* panel;
    {
        std::lock_guard<Mutex> lg(m_lock);
        auto iter = m_panels.end();
        if (m_panels.empty()){
            std::string error = header + ": No panels found.";
            m_logger.log(error, COLOR_RED);
            return error;
        }else if (panel_id != MAX_ID){
            iter = m_panels.find(panel_id);
        }else if (m_panels.size() == 1){
            iter = m_panels.begin();
        }else{
            std::string error = header + ": Multiple panels found. Please specify an ID.";
            m_logger.log(error, COLOR_RED);
            return error;
        }
        if (iter == m_panels.end()){
            std::string error = header + ": ID not found.";
            m_logger.log(error, COLOR_RED);
            return error;
        }
        panel = iter->second.panel;
    }
    //  `to_json()` runs outside `m_lock`: it takes the panel's session locks,
    //  and the tracker lock should not be held across them.
    config = panel->to_json().dump();
    return "";
}
std::string PanelTracker::run_controller_command(
    uint64_t console_id, uint64_t controller_index,
    Milliseconds duration,
    const char* command
){
    std::string header = make_header("controller_command", console_id);

    std::lock_guard<Mutex> lg(m_lock);

    std::string error;
    ControllerSession* controller = get_controller(error, header, console_id, controller_index);
    if (controller == nullptr){
        return error;
    }

    try{
        error = controller->try_run<AbstractController>(
            [=](AbstractController& controller){
                controller.run_string_command(duration, command);
            }
        );
    }catch (Exception& e){
        e.log(m_logger);
        error = e.to_str();
    }
    if (error.empty()){
        m_logger.log(header, COLOR_BLUE);
        return "";
    }else{
        m_logger.log(header + ": " + error, COLOR_RED);
        return error;
    }
}





uint64_t PanelTracker::new_panel_id(){
    std::lock_guard<Mutex> lg(m_lock);
    return ++m_panel_instance_counter;
}
void PanelTracker::add_panel(
    uint64_t panel_id,
    std::string name,
    TrackablePanel* panel
){
    std::lock_guard<Mutex> lg(m_lock);
    m_panels.insert_or_assign(
        panel_id,
        PanelData{std::move(name), panel, dynamic_cast<TrackableProgram*>(panel)}
    );
}
void PanelTracker::remove_panel(uint64_t panel_id){
    std::lock_guard<Mutex> lg(m_lock);
    m_panels.erase(panel_id);
}
uint64_t PanelTracker::add_console(uint64_t panel_id, TrackableConsole& console){
    std::lock_guard<Mutex> lg(m_lock);
    m_console_instance_counter++;
    m_consoles.emplace(
        std::piecewise_construct,
        std::forward_as_tuple(m_console_instance_counter),
        std::forward_as_tuple(&console, panel_id)
    );
    return m_console_instance_counter;
}
void PanelTracker::remove_console(uint64_t console_id){
    std::lock_guard<Mutex> lg(m_lock);
    m_consoles.erase(console_id);
}







}
