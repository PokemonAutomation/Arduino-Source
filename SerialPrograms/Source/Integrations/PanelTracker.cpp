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
#include "GameConsole/ConsoleProgram.h"
#include "GameConsole/MultiConsoleProgram.h"
#include "PanelTracker.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{

using namespace std::chrono_literals;

namespace{

//  Resolve an ID against a tracker map. MAX_ID means "the only one": it
//  resolves to the single entry when the map holds exactly one, and is an
//  error otherwise. On failure, `error` is set to the message and end()
//  is returned; the caller logs it. Callers must hold m_lock.
template <typename Map>
typename Map::const_iterator resolve_id(
    const Map& items, uint64_t id,
    const std::string& error_header, const std::string& noun,
    std::string& error
){
    if (items.empty()){
        error = error_header + ": No " + noun + " found.";
        return items.end();
    }else if (id != PanelTracker::MAX_ID){
        auto iter = items.find(id);
        if (iter == items.end()){
            error = error_header + ": ID not found.";
        }
        return iter;
    }else if (items.size() > 1){
        error = error_header + ": Multiple " + noun + " found. Please specify an ID.";
        return items.end();
    }else{
        return items.begin();
    }
}

bool allow_commands_while_running(const PanelDescriptor& descriptor){
    if (auto* console = dynamic_cast<const GameConsole::ConsoleProgramDescriptor*>(&descriptor)){
        return console->allow_commands_while_running();
    }
    if (auto* multi_console = dynamic_cast<const GameConsole::MultiConsoleProgramDescriptor*>(&descriptor)){
        return multi_console->allow_commands_while_running();
    }
    return false;
}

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
        state.name = panel.descriptor.identifier();
        state.console_ids = panel_console_ids(panel_id);
        if (panel.program != nullptr){
            state.has_program = true;
            state.last_state_change = panel.program->last_state_change();
            state.state = panel.program->current_state();
            state.allow_commands_while_running = allow_commands_while_running(panel.descriptor);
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
    if (id == PanelTracker::MAX_ID){
        return function_name + "()";
    }
    return function_name + "(ID = " + std::to_string(id) + ")";
}
TrackableProgram* PanelTracker::get_program(
    std::string& error,
    const std::string& error_header,
    uint64_t panel_id
){
    //  The lookup is over programs, not panels: panels without a program
    //  are not candidates, including for the MAX_ID default.
    std::map<uint64_t, TrackableProgram*> programs;
    for (const auto& [pid, panel] : m_panels){
        if (panel.program != nullptr){
            programs.emplace(pid, panel.program);
        }
    }
    auto iter = resolve_id(programs, panel_id, error_header, "programs", error);
    if (iter == programs.end()){
        m_logger.log(error, COLOR_RED);
        return nullptr;
    }
    return iter->second;
}
TrackableConsole* PanelTracker::get_console(
    std::string& error,
    const std::string& error_header,
    uint64_t console_id
){
    auto iter = resolve_id(m_consoles, console_id, error_header, "consoles", error);
    if (iter == m_consoles.end()){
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
    std::string error;

    TrackablePanel* panel;
    {
        std::lock_guard<Mutex> lg(m_lock);
        auto iter = resolve_id(m_panels, panel_id, header, "panels", error);
        if (iter == m_panels.end()){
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
std::string PanelTracker::set_config(uint64_t panel_id, const std::string& config){
    std::string header = make_header("set_config", panel_id);
    std::string error;

    TrackablePanel* panel;
    {
        std::lock_guard<Mutex> lg(m_lock);
        auto iter = resolve_id(m_panels, panel_id, header, "panels", error);
        if (iter == m_panels.end()){
            m_logger.log(error, COLOR_RED);
            return error;
        }
        //  Refuse to change settings while the panel's program runs. The
        //  option tree only disables widgets then; the values themselves stay
        //  writable, so the gate lives here, where every integration path
        //  meets. The check and the apply below cannot be atomic without
        //  holding the program's lock across `load_json()`, which would risk
        //  deadlock: listeners can call back into the program. This is the
        //  same race window the controller-command policy has, and an agent
        //  racing it would have to start a program mid-call on purpose.
        TrackableProgram* program = iter->second.program;
        if (program != nullptr){
            const ProgramState state = program->current_state();
            if (state == ProgramState::RUNNING || state == ProgramState::STOPPING){
                error = header + ": The program \"" + program->identifier() + "\" is "
                    + (state == ProgramState::RUNNING ? "running" : "stopping")
                    + ". Stop it before changing its settings.";
                m_logger.log(error, COLOR_RED);
                return error;
            }
        }
        panel = iter->second.panel;
    }
    //  Parse and apply outside `m_lock`: `load_json()` takes the panel's
    //  session locks and notifies listeners, and the tracker lock should not
    //  be held across them.
    JsonValue json;
    try{
        json = parse_json(config);
    }
    catch (const std::exception& e){
        error = header + ": Could not parse the config JSON: " + e.what();
        m_logger.log(error, COLOR_RED);
        return error;
    }
    if (!json.is_object()){
        error = header + ": The config must be a JSON object.";
        m_logger.log(error, COLOR_RED);
        return error;
    }
    panel->load_json(json);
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
    const PanelDescriptor& descriptor,
    TrackablePanel* panel
){
    std::lock_guard<Mutex> lg(m_lock);
    m_panels.emplace(
        panel_id,
        PanelData{descriptor, panel, dynamic_cast<TrackableProgram*>(panel)}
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
