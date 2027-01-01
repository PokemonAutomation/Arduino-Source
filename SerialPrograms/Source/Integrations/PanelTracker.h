/*  Panel Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A singleton class that keeps track of the open panels and their
 *  consoles. A panel may run a program. This allows Discord integration
 *  and the MCP server to safely interface with them.
 *
 */

#ifndef PokemonAutomation_PanelTracker_H
#define PokemonAutomation_PanelTracker_H

#include <vector>
#include <functional>
#include <map>
#include <memory>
#include <limits>
#include <string>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Logging/TaggedLogger.h"
#include "CommonFramework/Globals.h"
#include "Controllers/Joystick.h"
#include "NintendoSwitch/Controllers/NintendoSwitch_ControllerButtons.h"
#include "IntegrationsAPI.h"
#include "ProgramTrackerInterfaces.h"

namespace PokemonAutomation{

class ImageRGB32;
class VideoFeed;
class AudioFeed;
class PanelDescriptor;
class CancellableScope;


//  The state of an open panel and of its program.
struct PanelTrackingState{
    //  The panel's identifier, e.g. "NintendoSwitch:TurboA" or
    //  "GameConsole:VirtualConsole". Empty for Global Settings.
    std::string name;
    std::vector<uint64_t> console_ids;

    //  Whether the panel runs a program.
    bool has_program = false;
    //  Only set when there is a program.
    WallClock last_state_change{};
    //  Program State. Only set when there is a program.
    ProgramState state = ProgramState::NOT_READY;
    //  Whether the program accepts controller commands from outside while it
    //  runs. Only set when there is a program.
    bool allow_commands_while_running = false;
    //  Program stats. Only set when there is a program.
    std::string stats;
    //  How the program's last run ended. Only set when there is a program.
    LastProgramOutcome last_program_outcome;
};



class PanelTracker{
public:
    //  Sentinel ID meaning "the only open panel, console, or program". A
    //  lookup given MAX_ID resolves to the single entry when exactly one is
    //  open, and reports an error otherwise.
    static constexpr uint64_t MAX_ID = std::numeric_limits<uint64_t>::max();

    static PanelTracker& instance();

    //  Return all added panels, keyed by panel ID.
    //  This includes program-free panels like "GameConsole:VirtualConsole"
    //  and program panels like "NintendoSwitch:TurboA".
    std::map<uint64_t, PanelTrackingState> all_panels();
    //  Return all added program panels.
    //  Program-free panels like "GameConsole:VirtualConsole" are excluded.
    std::map<uint64_t, PanelTrackingState> all_programs();

    std::string grab_screenshot     (uint64_t console_id, std::shared_ptr<const ImageRGB32>& image);
    std::string reset_camera        (uint64_t console_id);
    std::string reset_controller    (uint64_t console_id, uint64_t controller_index);
//    void change_program (uint64_t program_id, std::string program_identifier);
    std::string start_program       (uint64_t panel_id);
    std::string stop_program        (uint64_t panel_id);

    //  Wait until the program's current run ends or "deadline" passes, then store
    //  how the run ended in "outcome": NO_OUTCOME if it is still running.
    //  If the program is not running, return at once with the outcome of its last
    //  run, or with an error if it was never started.
    //  Closing the panel during the wait is safe: that stops the program.
    //  If "is_caller_waiting" returns false, nobody needs the outcome anymore: stop
    //  waiting within a second. "outcome" is then NO_OUTCOME.
    //  If "scope" is cancelled first, throw the exception it was cancelled with.
    //  Returns an error string (empty on success).
    std::string wait_for_program_outcome(
        uint64_t panel_id, WallClock deadline, CancellableScope& scope,
        const std::function<bool()>& is_caller_waiting,
        LastProgramOutcome& outcome
    );

    //  Serialize the panel's configuration as JSON into `config`.
    //  Returns an error string (empty on success).
    //  The ID can be MAX_ID, which assumes there is only one panel and
    //  returns that panel's configuration.
    std::string get_config(uint64_t panel_id, std::string& config);


public:
    std::string run_controller_command(
        uint64_t console_id, uint64_t controller_index,
        Milliseconds duration,
        const char* command
    );
    std::string nsw_press_button(
        uint64_t console_id, uint64_t controller_index,
        Milliseconds duration,
        NintendoSwitch::Button button
    );
    std::string nsw_press_dpad(
        uint64_t console_id, uint64_t controller_index,
        Milliseconds duration,
        NintendoSwitch::DpadPosition position
    );
    std::string nsw_press_joystick(
        uint64_t console_id, uint64_t controller_index,
        Milliseconds duration,
        Integration::JoystickSide side,
        JoystickPosition position
    );


private:
    PanelTracker();
    PanelTracker(const PanelTracker&) = delete;
    void operator=(const PanelTracker&) = delete;


public:
    //  Return a new panel ID. Each `PanelSession` takes one when it is built,
    //  so the consoles it builds can register under it with `add_console()`.
    uint64_t new_panel_id();

    //  Add a panel to keep track of.
    //  The window UI calls this once the panel is fully built, and calls
    //  `remove_panel()` before it destroys the panel.
    //    - panel_id: a unique ID for the panel, generated via `new_panel_id()`.
    //    - descriptor: the panel's descriptor. It must outlive the panel.
    //    - panel: the pointer to the panel interface. Must not be null. If the
    //      panel is a program panel, the program interface is derived from it
    //      via `dynamic_cast`.
    void add_panel(
        uint64_t panel_id,
        const PanelDescriptor& descriptor,
        TrackablePanel* panel
    );
    void remove_panel(uint64_t panel_id);

    //  Track a console on a panel and return its assigned console ID.
    uint64_t add_console(uint64_t panel_id, TrackableConsole& console);
    void remove_console(uint64_t console_id);


private:
    static std::string make_header(const std::string& function_name, uint64_t id);
    //  Return the program interface of the panel, using the panel ID.
    //  The ID can be UINT64_MAX, which assumes there is only one program in the tracker
    //  and return that program.
    TrackableProgram* get_program(
        std::string& error,
        const std::string& error_header,
        uint64_t panel_id
    );
    TrackableConsole* get_console(
        std::string& error,
        const std::string& error_header,
        uint64_t console_id
    );
    ControllerSession* get_controller(
        std::string& error,
        const std::string& error_header,
        uint64_t console_id,
        uint64_t controller_index
    );
    //  Return the IDs of the consoles of panel `panel_id`. The caller must
    //  hold `m_lock`.
    std::vector<uint64_t> panel_console_ids(uint64_t panel_id) const;


private:
    struct PanelData{
        const PanelDescriptor& descriptor;
        TrackablePanel* panel;
        TrackableProgram* program;
    };

    TaggedLogger m_logger;

    Mutex m_lock;
    uint64_t m_panel_instance_counter = 0;
    uint64_t m_console_instance_counter = 0;
    //  panel ID -> PanelData
    std::map<uint64_t, PanelData> m_panels;
    //  Console ID -> Console it belongs to and the console ID
    std::map<uint64_t, std::pair<TrackableConsole*, uint64_t>> m_consoles;
};









}
#endif
