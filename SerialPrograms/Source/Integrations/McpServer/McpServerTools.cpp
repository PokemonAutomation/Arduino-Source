/*  MCP Server Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Each tool finds its console through `PanelTracker`, which tracks the
 *  program panel open in the main window and its consoles.
 *
 *  The controller tool sends command strings, like "A" or "B|JSL:0:1", to a
 *  console's controller. The tool sends them one at a time, waits for them
 *  to play out, and by default returns a screenshot taken a moment later.
 *
 *  A tool reports a problem the agent should react to (no console, a program
 *  is running, ...) by throwing `std::runtime_error`. `McpServer` turns it
 *  into a tool error with that message.
 *
 */

#include <algorithm>
#include <chrono>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/BitmapConversion.h"
#include "Common/Cpp/Filesystem/FileIO.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "Common/Cpp/Logging/LastLogTracker.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/Globals.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/Logging/Logger.h"
#include "Integrations/PanelTracker.h"
#include "McpServerTools.h"

namespace PokemonAutomation{
namespace Integration{

using namespace std::chrono_literals;
using Mcp::McpContent;
using Mcp::McpToolResult;


const std::string MCP_TOOL_INSTRUCTIONS =
    "You control a Nintendo Switch through SerialPrograms (Pokemon Automation). "
    "A microcontroller acts as the Switch's controller, and a capture card shows the Switch's screen.\n"
    "\n"
    "- Call get_status first. It names the panel open in SerialPrograms and lists its consoles. "
    "If the panel is a program, it also says whether the program is running.\n"
    "- Call get_config to read a panel's current settings as JSON. Pass the panel_id from "
    "get_status, or omit it when only one panel is open.\n"
    "- Call screenshot to see the screen. run_controller_commands also returns a screenshot, "
    "taken settle_ms after its commands finish.\n"
    "- To keep a screenshot as a file, e.g. to measure pixels or to test image detection, "
    "call screenshot with output \"path\" and format \"png\".\n"
    "- run_controller_commands is refused while a program runs on the console, unless get_status "
    "says that the program allows controller commands. "
    "If the user wants you to take over, ask them to stop the program in SerialPrograms.\n"
    "- start_program and stop_program start and stop the program of the open panel. "
    "Only call them when the user asks for it: a program can control the Switch by itself.\n"
    "- To follow a running program, call wait_for_program_update again and again. Each call returns a "
    "screenshot after timeout_seconds, or as soon as the program finishes or fails. "
    "Wait longer between updates on long runs: every image costs tokens.\n"
    "- Menus usually need a short press (80 ms) and 300 to 800 ms to animate. "
    "Walk by tilting a stick for a duration.\n"
    "- Switch controls: A confirms, B goes back, Home opens the Home menu.\n"
    "- A black screen may mean that the Switch is asleep or that no capture card is selected. Ask the user.\n"
    "- Call shutdown_app only when the user asks you to close SerialPrograms.";


namespace{


//  The JPEG quality of screenshots: high enough to read small text.
const int SCREENSHOT_JPEG_QUALITY = 85;

//  Screenshots returned as images are at most this wide by default: the width
//  of 720p video.
const size_t DEFAULT_MAX_SCREENSHOT_WIDTH = 1280;

//  The max width that keeps a screenshot at its full size.
const size_t NO_WIDTH_LIMIT = std::numeric_limits<size_t>::max();

//  The longest that the commands of one run_controller_commands call may take.
const Milliseconds MAX_INPUT_DURATION = 60s;

//  The longest command string that run_controller_commands accepts.
const size_t MAX_COMMAND_LENGTH = 100;

//  How long start_program waits before it reports the status. A program that
//  can't run, e.g. without a controller, stops right away.
const Milliseconds PROGRAM_START_CHECK_DELAY = 500ms;

//  run_controller_commands sends its next command once at most this much of
//  the earlier ones is still queued ahead of the Switch.
//  See `play_controller_commands()`.
const Milliseconds INPUT_LOOKAHEAD = 1000ms;


//  One command of a run_controller_commands call: the text that the
//  controller reads, e.g. "A,B" or "wait", and how long it lasts.
struct ControllerCommand{
    std::string text;
    Milliseconds duration{0};
};


//  The file format of a screenshot.
enum class ScreenshotFormat{
    //  Small, but loses some detail.
    JPG,
    //  Keeps every pixel exact.
    PNG,
};


//  Given a program state, return its name for agents, e.g. "running".
const char* program_state_name(ProgramState state){
    switch (state){
    case ProgramState::NOT_READY:
        return "not ready";
    case ProgramState::STOPPED:
        return "stopped";
    case ProgramState::RUNNING:
        return "running";
    case ProgramState::STOPPING:
        return "stopping";
    }
    return "in an unknown state";
}


//  Given how a program's run ended, return it as text for agents, e.g.
//  "finished", "was stopped" or "failed: No controller is connected."
std::string describe_last_program_outcome(const LastProgramOutcome& program_outcome){
    std::string description;
    switch (program_outcome.outcome){
    case ProgramOutcomeType::NO_OUTCOME:
        description = "has no outcome";
        break;
    case ProgramOutcomeType::FINISHED:
        description = "finished";
        break;
    case ProgramOutcomeType::FAILED:
        description = "failed";
        break;
    case ProgramOutcomeType::STOPPED:
        description = "was stopped";
        break;
    }
    return program_outcome.message.empty() ? description : description + ": " + program_outcome.message;
}


//  Given a tool's arguments and the name of an integer argument, return its
//  value. The tool's schema already checked that it is a whole number; it
//  may still arrive as a JSON float like 80.0.
int64_t get_integer_argument(const JsonObject& arguments, const std::string& name){
    return (int64_t)arguments.get_double_throw(name);
}


//  Return map: console ID -> parent panel ID
std::map<uint64_t, uint64_t> panel_consoles(const std::map<uint64_t, PanelTrackingState>& panels){
    std::map<uint64_t, uint64_t> console_to_panel;
    for (const auto& [panel_id, panel] : panels){
        for (uint64_t console_id : panel.console_ids){
            console_to_panel[console_id] = panel_id;
        }
    }
    return console_to_panel;
}


//  Given a tool's arguments, return the ID of the console to use: the
//  "console_id" argument, or the only open console if it is absent.
//  Throw `std::runtime_error` if no console is open, if several are open and
//  "console_id" is absent, or if no console has that ID.
uint64_t resolve_console_id(const JsonObject& arguments){
    const std::map<uint64_t, uint64_t> console_to_panel =
        panel_consoles(PanelTracker::instance().all_panels());
    if (arguments.get_value("console_id") != nullptr){
        uint64_t console_id = (uint64_t)get_integer_argument(arguments, "console_id");
        if (!console_to_panel.contains(console_id)){
            throw std::runtime_error(std::format(
                "No console has ID {}. Call get_status to see the open consoles.", console_id
            ));
        }
        return console_id;
    }
    if (console_to_panel.empty()){
        throw std::runtime_error(
            "No console is open. Ask the user to open a program or the Virtual Console in SerialPrograms."
        );
    }
    if (console_to_panel.size() > 1){
        throw std::runtime_error("Several consoles are open. Pass console_id; get_status lists them.");
    }
    return console_to_panel.begin()->first;
}


//  Given a console ID, return an error message for the agent if a program that
//  doesn't allow controller commands is running on that console, otherwise an
//  empty string.
std::string running_program_error(uint64_t console_id){
    const std::map<uint64_t, PanelTrackingState> panels = PanelTracker::instance().all_panels();
    const std::map<uint64_t, uint64_t> console_to_panel = panel_consoles(panels);
    auto console_iter = console_to_panel.find(console_id);
    if (console_iter == console_to_panel.end()){
        return "";
    }
    auto panel_iter = panels.find(console_iter->second);
    if (panel_iter == panels.end() || !panel_iter->second.has_program){
        return "";
    }
    if (panel_iter->second.allow_commands_while_running){
        return "";
    }
    const ProgramState state = panel_iter->second.state;
    if (state != ProgramState::RUNNING && state != ProgramState::STOPPING){
        return "";
    }
    return std::format(
        "The program \"{}\" is {} on console {}. Ask the user to stop it in SerialPrograms, or wait for it to finish.",
        panel_iter->second.name, program_state_name(state), console_id
    );
}

//  Given a console ID, throw `std::runtime_error` if a program is running on
//  that console: the program's inputs and the agent's would mix.
void throw_if_program_running(uint64_t console_id){
    const std::string error = running_program_error(console_id);
    if (!error.empty()){
        throw std::runtime_error(error);
    }
}


//  Given the arguments of run_controller_commands, return its commands, e.g.
//  [{"command": "Down", "duration_ms": 80}, {"command": "wait", "duration_ms": 300}].
//  The tool's schema already checked each command's fields.
//  Throw `std::runtime_error` if a command is longer than MAX_COMMAND_LENGTH,
//  or if the commands would take longer than MAX_INPUT_DURATION.
std::vector<ControllerCommand> read_controller_commands(const JsonObject& arguments){
    std::vector<ControllerCommand> commands;
    Milliseconds total_duration(0);
    for (const JsonValue& command_value : arguments.get_array_throw("commands")){
        const JsonObject& command_object = command_value.to_object_throw();
        ControllerCommand command{
            command_object.get_string_throw("command"),
            Milliseconds(get_integer_argument(command_object, "duration_ms"))
        };
        if (command.text.size() > MAX_COMMAND_LENGTH){
            throw std::runtime_error(std::format(
                "Command {} is {} characters long. A command may have at most {}.",
                commands.size() + 1, command.text.size(), MAX_COMMAND_LENGTH
            ));
        }
        total_duration += command.duration;
        commands.emplace_back(std::move(command));
    }
    if (total_duration > MAX_INPUT_DURATION){
        throw std::runtime_error(std::format(
            "The commands would take {} ms. One call may take at most {} ms.",
            total_duration.count(), MAX_INPUT_DURATION.count()
        ));
    }
    return commands;
}


//  Send controller string commands in order and wait until they have played out.
//
//  To avoid command sending blocks the current thread, this function waits before
//  each command launch until the command is close to its scheduled execution window.
//  It throws if there is a program running.
//
//  Note: the user's keyboard can still send input to the console, which
//  replaces the queued commands, and the console's video losing keyboard focus
//  cancels them.
void play_controller_commands(
    uint64_t console_id,
    uint64_t controller_index,
    const std::vector<ControllerCommand>& commands,
    CancellableScope& scope
){
    //  When the commands sent so far will have played out.
    WallClock queued_until = current_time();
    size_t sent_commands = 0;
    try{
        for (const ControllerCommand& command : commands){
            scope.wait_until(queued_until - INPUT_LOOKAHEAD);
            throw_if_program_running(console_id);
            const std::string error = PanelTracker::instance().run_controller_command(
                console_id, controller_index, command.duration, command.text.c_str()
            );
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            queued_until = std::max(queued_until, current_time()) + command.duration;
            sent_commands++;
        }
        scope.wait_until(queued_until);
    }catch (const std::runtime_error& error){
        if (sent_commands == 0){
            throw;
        }
        throw std::runtime_error(sent_commands < commands.size()
            ? std::format(
                "Command {} of {} (\"{}\") failed: {} The commands before it still play out.",
                sent_commands + 1, commands.size(), commands[sent_commands].text, error.what()
            )
            : std::format("The call ended before its commands finished: {}", error.what())
        );
    }
}


//  Given a screen image, return the bytes of an image file in that format.
//  Throw `std::runtime_error` if the image can't be encoded.
std::vector<uint8_t> encode_screenshot(const ImageViewRGB32& image, ScreenshotFormat format){
    //  An `ImageRGB32` stores each pixel as the bytes B, G, R, A, which OpenCV
    //  calls BGRA. The screen has no transparency, so drop the alpha.
    cv::Mat bgr_image;
    cv::cvtColor(to_OpenCV_ref(image), bgr_image, cv::COLOR_BGRA2BGR);

    std::vector<uint8_t> file_bytes;
    const bool is_encoded = format == ScreenshotFormat::PNG
        ? cv::imencode(".png", bgr_image, file_bytes)
        : cv::imencode(".jpg", bgr_image, file_bytes, {cv::IMWRITE_JPEG_QUALITY, SCREENSHOT_JPEG_QUALITY});
    if (!is_encoded){
        throw std::runtime_error("Unable to encode the screenshot.");
    }
    return file_bytes;
}


//  Given a console ID and the widest image the agent wants, return the
//  console's current frame, shrunk to "max_width" if it is wider.
//  Pass `NO_WIDTH_LIMIT` to keep the full size.
//  Throw `std::runtime_error` if the console is gone or has no video.
std::shared_ptr<const ImageRGB32> grab_frame(uint64_t console_id, size_t max_width){
    std::shared_ptr<const ImageRGB32> frame;
    std::string error = PanelTracker::instance().grab_screenshot(console_id, frame);
    if (!error.empty()){
        throw std::runtime_error(error);
    }
    if (frame == nullptr || !*frame){
        throw std::runtime_error(std::format(
            "Console {} has no video. Ask the user to select the capture card in SerialPrograms.", console_id
        ));
    }
    if (frame->width() <= max_width){
        return frame;
    }
    const size_t scaled_height = frame->height() * max_width / frame->width();
    return std::make_shared<const ImageRGB32>(frame->scale_to(max_width, scaled_height));
}


//  Given a console ID, return its current frame as an MCP image block.
//  See `grab_frame()` for "max_width" and the errors thrown.
McpContent take_screenshot(uint64_t console_id, size_t max_width, ScreenshotFormat format){
    const std::shared_ptr<const ImageRGB32> frame = grab_frame(console_id, max_width);
    return McpContent::make_image(
        pack_uchar_vector_to_base64(encode_screenshot(*frame, format)),
        format == ScreenshotFormat::PNG ? "image/png" : "image/jpeg"
    );
}


//  Given a console ID, save its current frame in the app's screenshot folder,
//  where the Screenshot button also saves. Return the path of the new file,
//  e.g. ".../Screenshots/screenshot-20261231-140322123456.png".
//  See `grab_frame()` for "max_width" and the errors thrown.
//  Also throw `std::runtime_error` if the file can't be written.
std::string save_screenshot(
    uint64_t console_id, size_t max_width, ScreenshotFormat format, Logger& logger
){
    const std::shared_ptr<const ImageRGB32> frame = grab_frame(console_id, max_width);
    const std::string path = SCREENSHOTS_PATH() + "screenshot-" + now_to_filestring()
        + (format == ScreenshotFormat::PNG ? ".png" : ".jpg");
    const std::vector<uint8_t> file_bytes = encode_screenshot(*frame, format);

    logger.log("Saving screenshot to: " + path, COLOR_PURPLE);
    Filesystem::create_directories(Filesystem::Path(SCREENSHOTS_PATH()));
    FileIO file(Filesystem::Path(path), FileMode::WRITE | FileMode::BINARY);
    if (!file.is_open()
        || file.write(file_bytes.data(), file_bytes.size()) != file_bytes.size()
        || !file.flush()
    ){
        throw std::runtime_error("Unable to save the screenshot to: " + path);
    }
    return path;
}


//  Given a console ID and the panel it belongs to, return a line about the
//  console for get_status, e.g. "Console 3 (panel 2): video 1920x1080".
std::string describe_console(uint64_t console_id, uint64_t panel_id){
    std::string description = std::format("Console {} (panel {})", console_id, panel_id);
    std::shared_ptr<const ImageRGB32> frame;
    const std::string error = PanelTracker::instance().grab_screenshot(console_id, frame);
    if (!error.empty()){
        return description + ": closed";
    }
    return description + (frame != nullptr && *frame
        ? std::format(": video {}x{}", frame->width(), frame->height())
        : std::string(": no video")
    );
}


//  Given a panel ID and its state, return a line about the panel for
//  get_status, e.g. "Panel 2: GameConsole:VirtualConsole, no program",
//  "Panel 4: NintendoSwitch:TurboA, program stopped, last run finished" or
//  "Panel 5: GameConsole:SnapshotDumper, program running, allows controller commands".
std::string describe_panel(uint64_t panel_id, const PanelTrackingState& panel){
    std::string description = std::format("Panel {}: ", panel_id);
    //  Global Settings is the one panel without an identifier.
    description += panel.name.empty() ? "(no name)" : panel.name;
    if (!panel.has_program){
        return description + ", no program";
    }
    return description + ", program " + program_state_name(panel.state)
        + (panel.allow_commands_while_running ? ", allows controller commands" : "")
        + (panel.last_program_outcome.outcome == ProgramOutcomeType::NO_OUTCOME
            ? ""
            : ", last run " + describe_last_program_outcome(panel.last_program_outcome)
        );
}


//  Return the get_status text: SerialPrograms' version, the open panel with
//  its program's state, last run and stats if it has a program, and each
//  console's video size.
std::string describe_status(){
    const std::map<uint64_t, PanelTrackingState> panels = PanelTracker::instance().all_panels();
    const std::map<uint64_t, uint64_t> console_to_panel = panel_consoles(panels);

    std::string status = "SerialPrograms " + PROGRAM_VERSION + "\n\nOpen programs:\n";
    if (panels.empty()){
        status += "- None. Ask the user to open a panel in SerialPrograms.\n";
    }
    for (const auto& [panel_id, panel] : panels){
        status += "- " + describe_panel(panel_id, panel) + "\n";
        if (panel.has_program && !panel.stats.empty()){
            status += "  Stats: " + panel.stats + "\n";
        }
    }

    status += "\nConsoles:\n";
    if (console_to_panel.empty()){
        status += "- None. Ask the user to open a program or the Virtual Console in SerialPrograms.\n";
    }
    for (const auto& [console_id, panel_id] : console_to_panel){
        status += "- " + describe_console(console_id, panel_id) + "\n";
    }
    status += "\nrun_controller_commands uses controller 0 unless you pass controller_index.";
    return status;
}


//  Given a tool's arguments, return its "panel_id" argument, or
//  `PanelTracker::MAX_ID` (the only open one) if it is absent.
uint64_t get_panel_id_argument(const JsonObject& arguments){
    if (arguments.get_value("panel_id") == nullptr){
        return PanelTracker::MAX_ID;
    }
    return (uint64_t)get_integer_argument(arguments, "panel_id");
}


//  Given a tool's arguments, return the ID of the panel whose program to use:
//  the "panel_id" argument, or the only open program's panel if it is absent.
//  Throw `std::runtime_error` if it is absent and not exactly one program is open.
uint64_t get_program_panel_id(const JsonObject& arguments){
    const uint64_t panel_id = get_panel_id_argument(arguments);
    if (panel_id != PanelTracker::MAX_ID){
        return panel_id;
    }
    const std::map<uint64_t, PanelTrackingState> programs = PanelTracker::instance().all_programs();
    if (programs.empty()){
        throw std::runtime_error("No program is open. Ask the user to open one in SerialPrograms.");
    }
    if (programs.size() > 1){
        throw std::runtime_error("Several programs are open. Pass panel_id; get_status lists them.");
    }
    return programs.begin()->first;
}


//  Given a program's panel, wait until the program ends or "timeout" passes. The
//  program wakes this thread when it ends. Return at once if it has already ended.
//  Return a sentence that says how the program ended, or that it is still running.
//  Throw `std::runtime_error` if the panel is closed or its program was never
//  started. "scope" ends the wait early by throwing when the MCP server stops.
//  Also throw if "context" says that the client no longer waits for the result.
std::string wait_for_program_end(
    uint64_t panel_id, Seconds timeout, CancellableScope& scope, const Mcp::ToolCallContext& context
){
    LastProgramOutcome program_outcome;
    const std::string error = PanelTracker::instance().wait_for_program_outcome(
        panel_id, current_time() + timeout, scope,
        [&context]{ return context.client_is_waiting(); },
        program_outcome
    );
    if (!context.client_is_waiting()){
        //  Nobody gets the result, so don't take screenshots for it.
        throw std::runtime_error("The client no longer waits for this call, so it ended early.");
    }
    if (!error.empty()){
        throw std::runtime_error(error);
    }
    if (program_outcome.outcome == ProgramOutcomeType::NO_OUTCOME){
        return std::format(
            "The program is still running after {} seconds. "
            "Call wait_for_program_update to keep following it.",
            timeout.count()
        );
    }
    return "The program " + describe_last_program_outcome(program_outcome);
}


//  Given a program's panel, wait like `wait_for_program_end()`, then return what
//  that says, the status, and a screenshot of each of the panel's consoles.
//  A console without video gets a line of text in place of its screenshot, so
//  the agent still learns how the program ended.
McpToolResult wait_for_program_update(
    uint64_t panel_id, Seconds timeout, CancellableScope& scope, const Mcp::ToolCallContext& context
){
    const std::string summary = wait_for_program_end(panel_id, timeout, scope, context);
    McpToolResult update = McpToolResult::text(summary + "\n\n" + describe_status());

    //  If the panel was closed during the wait, it has no consoles here.
    for (const auto& [console_id, console_panel_id] : panel_consoles(PanelTracker::instance().all_panels())){
        if (console_panel_id != panel_id){
            continue;
        }
        try{
            const McpContent screenshot =
                take_screenshot(console_id, DEFAULT_MAX_SCREENSHOT_WIDTH, ScreenshotFormat::JPG);
            update.content.emplace_back(McpContent::make_text(std::format("Console {}:", console_id)));
            update.content.emplace_back(screenshot);
        }catch (const std::exception& error){
            update.content.emplace_back(McpContent::make_text(
                std::format("No screenshot of console {}: {}", console_id, error.what())
            ));
        }
    }
    return update;
}


}



void register_mcp_tools(
    Mcp::ToolRegistry& tools,
    Logger& logger,
    CancellableScope& tool_scope,
    std::function<void()> close_app
){
    //  Properties shared by several tools. Each is one "name": {schema} entry.
    const std::string console_id_property = R"("console_id": {
        "type": "integer", "minimum": 1,
        "description": "The console to use, from get_status. Omit it when only one console is open."
    })";
    const std::string screenshot_property = R"("screenshot": {
        "type": "boolean", "default": true,
        "description": "Return a screenshot after the inputs."
    })";
    const std::string settle_ms_property = R"("settle_ms": {
        "type": "integer", "minimum": 0, "maximum": 10000, "default": 500,
        "description": "Wait this long after the inputs finish before taking the screenshot."
    })";
    const std::string no_arguments_schema = R"({"type": "object", "properties": {}, "additionalProperties": false})";

    tools.add_tool(
        "get_status",
        "Name the open program panels in SerialPrograms, give their states, stats and how their last runs ended, "
        "and list its consoles with their video sizes.",
        parse_json(no_arguments_schema),
        [](const JsonValue&){
            return McpToolResult::text(describe_status());
        }
    );

    tools.add_tool(
        "get_config",
        "Return the open panel's configuration as a JSON document: its program options and its "
        "console, video, audio, controller, and overlay setup.",
        parse_json(R"({"type": "object", "properties": {
            "panel_id": {
                "type": "integer", "minimum": 1,
                "description": "The panel to read, from get_status. Omit it when only one panel is open."
            }
        }, "additionalProperties": false})"),
        [](const JsonValue& arguments_value){
            const uint64_t panel_id = get_panel_id_argument(arguments_value.to_object_throw());
            std::string config;
            const std::string error = PanelTracker::instance().get_config(panel_id, config);
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            return McpToolResult::text(std::move(config));
        }
    );

    tools.add_tool(
        "screenshot",
        "Capture the Switch's screen. Return the image, or save it in SerialPrograms' "
        "screenshot folder and return the file's path.",
        parse_json(R"({"type": "object", "properties": {)" + console_id_property + R"(,
            "output": {
                "type": "string", "enum": ["image", "path"], "default": "image",
                "description": "\"image\" returns the image itself. \"path\" saves it to a file and returns only the file's full path."
            },
            "format": {
                "type": "string", "enum": ["jpg", "png"], "default": "jpg",
                "description": "\"jpg\" is small. \"png\" keeps every pixel exact."
            },
            "max_width": {
                "type": "integer", "minimum": 64, "maximum": 3840,
                "description": "The widest the image may be, in pixels. A wider frame is shrunk to this width; a smaller one keeps its size and is never enlarged. If omitted, it is 1280 (720p) for a returned image, and a saved file keeps the video's native size."
            }
        }, "additionalProperties": false})"),
        [&logger](const JsonValue& arguments_value){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const uint64_t console_id = resolve_console_id(arguments);
            const bool save_to_file = arguments.get_string_throw("output") == "path";
            const ScreenshotFormat format = arguments.get_string_throw("format") == "png"
                ? ScreenshotFormat::PNG
                : ScreenshotFormat::JPG;

            size_t max_width = save_to_file ? NO_WIDTH_LIMIT : DEFAULT_MAX_SCREENSHOT_WIDTH;
            if (arguments.get_value("max_width") != nullptr){
                max_width = (size_t)get_integer_argument(arguments, "max_width");
            }

            if (save_to_file){
                return McpToolResult::text(save_screenshot(console_id, max_width, format, logger));
            }
            McpToolResult result;
            result.content.emplace_back(take_screenshot(console_id, max_width, format));
            return result;
        }
    );

    tools.add_tool(
        "run_controller_commands",
        "Send commands to a console's controller, one after another, then return a screenshot. "
        "Each command lasts its duration_ms, and the next one starts right after it.\n"
        "The controller reads each command in its own format.\n"
        "- Pro Controller and Wired Controller: buttons to hold together, joined by commas, e.g. \"A\" or \"L,R\". "
        "The buttons are A B X Y L R ZL ZR + - Home Capture, and LJ and RJ (pressing a joystick in). "
        "Up Down Left Right press the D-pad, and two of them make a diagonal, e.g. \"Up,Right\". "
        "Add |JSL:x:y or |JSR:x:y to tilt the left or right stick, with x and y from -1 to 1 "
        "(+x is right, +y is up), e.g. \"JSL:0:1\" pushes left joystick up and \"B|JSL:1:0\" pushes left joystick right while holding B.\n"
        "- Left or Right Joycon: the same, with JS:x:y for its one stick. "
        "On the left Joycon, Up Down Left Right are its arrow buttons.\n"
        "- \"wait\" holds nothing for duration_ms. Two presses of the same button in a row run together "
        "into one long press, so put a wait between them: "
        "\"Down\" 80 ms, \"wait\" 300 ms, \"Down\" 80 ms moves down a menu twice.",
        parse_json(R"({"type": "object", "properties": {
            "commands": {
                "type": "array", "minItems": 1, "maxItems": 100,
                "description": "The commands, in the order to run them.",
                "items": {
                    "type": "object",
                    "properties": {
                        "command": {
                            "type": "string",
                            "description": "What the controller does, e.g. \"A\", \"B|JSL:0:1\" or \"wait\"."
                        },
                        "duration_ms": {
                            "type": "integer", "minimum": 0, "maximum": 60000,
                            "description": "How long the command lasts. A button press usually needs 80 ms."
                        }
                    },
                    "required": ["command", "duration_ms"],
                    "additionalProperties": false
                }
            },
            "controller_index": {
                "type": "integer", "minimum": 0, "default": 0,
                "description": "Which of the console's controllers to use. Most consoles have only controller 0."
            },
            )" + console_id_property + "," + screenshot_property + "," + settle_ms_property + R"(
        }, "required": ["commands"], "additionalProperties": false})"),
        [&tool_scope](const JsonValue& arguments_value){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const std::vector<ControllerCommand> commands = read_controller_commands(arguments);
            const uint64_t console_id = resolve_console_id(arguments);
            const uint64_t controller_index = (uint64_t)get_integer_argument(arguments, "controller_index");
            play_controller_commands(console_id, controller_index, commands, tool_scope);

            McpToolResult result = McpToolResult::text(std::format(
                "Ran {} command{} on controller {} of console {}.",
                commands.size(), commands.size() == 1 ? "" : "s", controller_index, console_id
            ));
            if (!arguments.get_boolean_throw("screenshot")){
                return result;
            }
            tool_scope.wait_for(Milliseconds(get_integer_argument(arguments, "settle_ms")));
            result.content.emplace_back(
                take_screenshot(console_id, DEFAULT_MAX_SCREENSHOT_WIDTH, ScreenshotFormat::JPG)
            );
            return result;
        }
    );

    const std::string program_panel_id_property = R"("panel_id": {
        "type": "integer", "minimum": 1,
        "description": "The panel of the program, from get_status. Omit it when only one program is open."
    })";
    const std::string program_panel_schema = R"({"type": "object", "properties": {)" + program_panel_id_property
        + R"(}, "additionalProperties": false})";

    tools.add_tool(
        "start_program",
        "Start the program of the open panel, like its Start button does, and return the status. "
        "To see its progress and how it ends, call wait_for_program_update afterwards. "
        "Only call this when the user asks for it: many programs control the Switch by themselves.",
        parse_json(program_panel_schema),
        [&tool_scope](const JsonValue& arguments_value){
            const uint64_t panel_id = get_panel_id_argument(arguments_value.to_object_throw());
            const std::string error = PanelTracker::instance().start_program(panel_id);
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            tool_scope.wait_for(PROGRAM_START_CHECK_DELAY);
            return McpToolResult::text(
                "Started the program. If it is already stopped below, call get_logs to see why.\n\n"
                + describe_status()
            );
        }
    );

    tools.add_tool(
        "wait_for_program_update",
        "Wait for the next update of a running program: a screenshot and the status after timeout_seconds, "
        "or as soon as the program finishes, fails or is stopped. Says which of these happened. "
        "Call it again and again to watch a program, like a person who looks at the screen now and then. "
        "If something goes wrong on the screen, tell the user, or call stop_program if they asked you to run the program. "
        "If the program has already ended, return at once. "
        "If it failed, get_logs helps to find out why.",
        parse_json(R"({"type": "object", "properties": {)" + program_panel_id_property + R"(,
            "timeout_seconds": {
                "type": "integer", "minimum": 1, "maximum": 86400, "default": 30,
                "description": "How long until the update if the program keeps running. The program keeps running after it. Your MCP client may end a long call earlier: Claude Code does after 60 seconds, unless this server's timeout in its MCP settings is higher."
            }
        }, "additionalProperties": false})"),
        [&tool_scope](const JsonValue& arguments_value, const Mcp::ToolCallContext& context){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const Seconds timeout(get_integer_argument(arguments, "timeout_seconds"));
            return wait_for_program_update(get_program_panel_id(arguments), timeout, tool_scope, context);
        }
    );

    tools.add_tool(
        "stop_program",
        "Stop the program of the open panel, like its Stop button does, and wait until it has stopped.",
        parse_json(program_panel_schema),
        [](const JsonValue& arguments_value){
            const uint64_t panel_id = get_panel_id_argument(arguments_value.to_object_throw());
            const std::string error = PanelTracker::instance().stop_program(panel_id);
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            return McpToolResult::text("Stopped the program.");
        }
    );

    tools.add_tool(
        "get_logs",
        "Return the latest lines of SerialPrograms' log, oldest first: "
        "what the program did, connection problems and errors.",
        parse_json(R"({"type": "object", "properties": {
            "count": {
                "type": "integer", "minimum": 1, "maximum": 1000, "default": 100,
                "description": "How many lines to return."
            }
        }, "additionalProperties": false})"),
        [](const JsonValue& arguments_value){
            const int64_t count = get_integer_argument(arguments_value.to_object_throw(), "count");
            std::string log_text;
            for (const LogLine& line : global_last_log_history().get_recent((size_t)count)){
                log_text += line.text + "\n";
            }
            return McpToolResult::text(std::move(log_text));
        }
    );

    tools.add_tool(
        "shutdown_app",
        "Close SerialPrograms. This stops any running program and ends "
        "this MCP connection.",
        parse_json(no_arguments_schema),
        [&logger, close_serial_programs = std::move(close_app)](const JsonValue&){
            logger.log("An agent asked to close SerialPrograms.", COLOR_BLUE);
            close_serial_programs();
            return McpToolResult::text("SerialPrograms is closing.");
        }
    );
}



}
}
