/*  MCP Server Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Each tool finds its console through `ProgramTracker`, which tracks the
 *  consoles of the program open in the main window. An agent usually has one
 *  console to work with, so "console_id" is optional in every tool.
 *
 *  The controller tool sends command strings, like "A" or "B|JSL:0:1", to a
 *  console's controller, which reads them in its own format
 *  (`AbstractController::run_string_command()`). The tool sends them one at a
 *  time, waits for them to play out, and by default returns a screenshot
 *  taken a moment later. So the agent sees the result of its inputs in one
 *  call.
 *
 *  A tool reports a problem the agent should react to (no console, a program
 *  is running, ...) by throwing `std::runtime_error`. `McpServer` turns it
 *  into a tool error with that message.
 *
 */

#include <algorithm>
#include <chrono>
#include <format>
#include <map>
#include <stdexcept>
#include <vector>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/BitmapConversion.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "Common/Cpp/Logging/LastLogTracker.h"
#include "CommonFramework/Globals.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/Logging/Logger.h"
#include "Integrations/ProgramTracker.h"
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
    "- Call get_status first. It lists the open program, its consoles, "
    "and whether the program is running.\n"
    "- Call screenshot to see the screen. run_controller_commands also returns a screenshot, "
    "taken settle_ms after its commands finish.\n"
    "- run_controller_commands is refused while a program runs on the console. "
    "If the user wants you to take over, ask them to stop the program in SerialPrograms.\n"
    "- Menus usually need a short press (80 ms) and 300 to 800 ms to animate. "
    "Walk by tilting a stick for a duration.\n"
    "- Switch controls: A confirms, B goes back, Home opens the Home menu.\n"
    "- A black screen may mean that the Switch is asleep or that no capture card is selected. Ask the user.\n"
    "- Call shutdown_app only when the user asks you to close SerialPrograms.";


namespace{


//  The JPEG quality of screenshots: high enough to read small text.
const int SCREENSHOT_JPEG_QUALITY = 85;

//  Input tools return screenshots at most this wide.
const size_t INPUT_TOOL_SCREENSHOT_WIDTH = 1280;

//  The longest that the commands of one run_controller_commands call may take.
const Milliseconds MAX_INPUT_DURATION = 60s;

//  The longest command string that run_controller_commands accepts.
const size_t MAX_COMMAND_LENGTH = 100;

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


//  Given a tool's arguments and the name of an integer argument, return its
//  value. The tool's schema already checked that it is a whole number; it
//  may still arrive as a JSON float like 80.0.
int64_t get_integer_argument(const JsonObject& arguments, const std::string& name){
    return (int64_t)arguments.get_double_throw(name);
}


//  Return each tracked console's ID mapped to the ID of the program that owns
//  it, e.g. {3: 2} for program 2 with console 3. `ProgramTracker` only tracks
//  the consoles of programs, so a panel without a program, like the Virtual
//  Console, adds none.
std::map<uint64_t, uint64_t> program_consoles(const std::map<uint64_t, ProgramTrackingState>& programs){
    std::map<uint64_t, uint64_t> console_to_program;
    for (const auto& [program_id, program] : programs){
        for (uint64_t console_id : program.console_ids){
            console_to_program[console_id] = program_id;
        }
    }
    return console_to_program;
}


//  Given a tool's arguments, return the ID of the console to use: the
//  "console_id" argument, or the only open console if it is absent.
//  Throw `std::runtime_error` if no console is open, if several are open and
//  "console_id" is absent, or if no console has that ID.
uint64_t resolve_console_id(const JsonObject& arguments){
    const std::map<uint64_t, uint64_t> console_to_program =
        program_consoles(ProgramTracker::instance().all_programs());
    if (arguments.get_value("console_id") != nullptr){
        uint64_t console_id = (uint64_t)get_integer_argument(arguments, "console_id");
        if (!console_to_program.contains(console_id)){
            throw std::runtime_error(std::format(
                "No console has ID {}. Call get_status to see the open consoles.", console_id
            ));
        }
        return console_id;
    }
    if (console_to_program.empty()){
        throw std::runtime_error("No console is open. Ask the user to open a program in SerialPrograms.");
    }
    if (console_to_program.size() > 1){
        throw std::runtime_error("Several consoles are open. Pass console_id; get_status lists them.");
    }
    return console_to_program.begin()->first;
}


//  Given a console ID, return an error message for the agent if a program is
//  running on that console, otherwise an empty string.
std::string running_program_error(uint64_t console_id){
    const std::map<uint64_t, ProgramTrackingState> programs = ProgramTracker::instance().all_programs();
    const std::map<uint64_t, uint64_t> console_to_program = program_consoles(programs);
    auto console_iter = console_to_program.find(console_id);
    if (console_iter == console_to_program.end()){
        return "";
    }
    const uint64_t program_id = console_iter->second;
    auto program_iter = programs.find(program_id);
    if (program_iter == programs.end()){
        return "";
    }
    const ProgramState state = program_iter->second.state;
    if (state != ProgramState::RUNNING && state != ProgramState::STOPPING){
        return "";
    }
    return std::format(
        "Program {} is {} on console {}. Ask the user to stop it in SerialPrograms, or wait for it to finish.",
        program_id, program_state_name(state), console_id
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


//  Given a console ID, the index of one of its controllers and the commands
//  to send to it (from `read_controller_commands()`), send them in order and
//  wait until they have played out. Each command lasts its duration, and the
//  next one starts right after it. `ProgramTracker::run_controller_command()`
//  sends each one, and the controller reads it in its own format.
//
//  Each command is sent once at most INPUT_LOOKAHEAD of the earlier ones is
//  still queued ahead of the Switch:
//  - Sending blocks while the controller's command queue is full, and it runs
//    while the tracker's lock is held, which the main window also takes.
//    Sending one command at a time never fills the queue.
//  - Before each command, the console is checked for a running program. A
//    program the user starts meanwhile runs once the queued commands end:
//    starting a program does not clear them.
//  - "canceller" can end the call between commands. The commands already
//    queued still play out.
//
//  Meanwhile, the user's keyboard can still send input to the console, which
//  replaces the queued commands, and the console's video losing keyboard focus
//  cancels them.
//
//  Throw `std::runtime_error` if the console closes, a program runs on it, the
//  controller can't take a command, or "canceller" cancels the call. The
//  message says which command failed if the error comes partway.
void play_controller_commands(
    uint64_t console_id,
    uint64_t controller_index,
    const std::vector<ControllerCommand>& commands,
    McpToolCanceller& canceller
){
    //  When the commands sent so far will have played out.
    WallClock queued_until = current_time();
    size_t sent_commands = 0;
    try{
        for (const ControllerCommand& command : commands){
            canceller.wait_until(queued_until - INPUT_LOOKAHEAD);
            throw_if_program_running(console_id);
            const std::string error = ProgramTracker::instance().run_controller_command(
                console_id, controller_index, command.duration, command.text.c_str()
            );
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            queued_until = std::max(queued_until, current_time()) + command.duration;
            sent_commands++;
        }
        canceller.wait_until(queued_until);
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


//  Given a screen image, return it as base64 JPEG data for an MCP image block.
std::string encode_jpeg_base64(const ImageViewRGB32& image){
    //  An `ImageRGB32` stores each pixel as the bytes B, G, R, A, which OpenCV
    //  calls BGRA. JPEG has no alpha, so drop it first.
    cv::Mat bgr_image;
    cv::cvtColor(to_OpenCV_ref(image), bgr_image, cv::COLOR_BGRA2BGR);
    std::vector<uint8_t> jpeg_bytes;
    cv::imencode(".jpg", bgr_image, jpeg_bytes, {cv::IMWRITE_JPEG_QUALITY, SCREENSHOT_JPEG_QUALITY});
    return pack_uchar_vector_to_base64(jpeg_bytes);
}


//  Given a console ID and the widest image the agent wants, return the
//  console's current frame as a JPEG image block, shrunk to "max_width" if it
//  is wider.
//  Throw `std::runtime_error` if the console is gone or has no video.
McpContent take_screenshot(uint64_t console_id, size_t max_width){
    std::shared_ptr<const ImageRGB32> frame;
    std::string error = ProgramTracker::instance().grab_screenshot(console_id, frame);
    if (!error.empty()){
        throw std::runtime_error(error);
    }
    if (frame == nullptr || !*frame){
        throw std::runtime_error(std::format(
            "Console {} has no video. Ask the user to select the capture card in SerialPrograms.", console_id
        ));
    }
    if (frame->width() <= max_width){
        return McpContent::make_image(encode_jpeg_base64(*frame), "image/jpeg");
    }
    const size_t scaled_height = frame->height() * max_width / frame->width();
    ImageRGB32 scaled_frame = frame->scale_to(max_width, scaled_height);
    return McpContent::make_image(encode_jpeg_base64(scaled_frame), "image/jpeg");
}


//  Given a console ID and the program that owns it, return a line about the
//  console for get_status, e.g. "Console 3 (program 2): video 1920x1080".
std::string describe_console(uint64_t console_id, uint64_t program_id){
    std::string description = std::format("Console {} (program {})", console_id, program_id);
    std::shared_ptr<const ImageRGB32> frame;
    const std::string error = ProgramTracker::instance().grab_screenshot(console_id, frame);
    if (!error.empty()){
        return description + ": closed";
    }
    return description + (frame != nullptr && *frame
        ? std::format(": video {}x{}", frame->width(), frame->height())
        : std::string(": no video")
    );
}


//  Return the get_status text: SerialPrograms' version, the open programs and
//  their states, and each console's video size.
std::string describe_status(){
    const std::map<uint64_t, ProgramTrackingState> programs = ProgramTracker::instance().all_programs();
    const std::map<uint64_t, uint64_t> console_to_program = program_consoles(programs);

    std::string status = "SerialPrograms " + PROGRAM_VERSION + "\n\nPrograms:\n";
    if (programs.empty()){
        status += "- None. The open panel is not a program, or no panel is open.\n";
    }
    for (const auto& [program_id, program] : programs){
        status += std::format(
            "- Program {}: {} ({})\n", program_id, program.program_name, program_state_name(program.state)
        );
        if (!program.stats.empty()){
            status += "  Stats: " + program.stats + "\n";
        }
    }

    status += "\nConsoles:\n";
    if (console_to_program.empty()){
        status += "- None. Ask the user to open a program in SerialPrograms.\n";
    }
    for (const auto& [console_id, program_id] : console_to_program){
        status += "- " + describe_console(console_id, program_id) + "\n";
    }
    status += "\nrun_controller_commands uses controller 0 unless you pass controller_index.";
    return status;
}


}



void McpToolCanceller::reset(){
    std::lock_guard<Mutex> lg(m_lock);
    m_cancelled = false;
}
void McpToolCanceller::cancel(){
    std::lock_guard<Mutex> lg(m_lock);
    m_cancelled = true;
    m_cv.notify_all();
}
void McpToolCanceller::wait_until(WallClock deadline){
    std::unique_lock<Mutex> lg(m_lock);
    const WallClock now = current_time();
    if (deadline > now){
        m_cv.wait_for(lg, deadline - now, [this]{ return m_cancelled; });
    }
    if (m_cancelled){
        throw std::runtime_error("The MCP server is stopping, so this call ended early.");
    }
}
void McpToolCanceller::wait_for(Milliseconds duration){
    wait_until(current_time() + duration);
}


void register_mcp_tools(
    Mcp::ToolRegistry& tools,
    McpToolCanceller& canceller,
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
        "List the open program and its consoles: the program's state and stats, "
        "and each console's video size.",
        parse_json(no_arguments_schema),
        [](const JsonValue&){
            return McpToolResult::text(describe_status());
        }
    );

    tools.add_tool(
        "screenshot",
        "Capture the Switch's screen as a JPEG image.",
        parse_json(R"({"type": "object", "properties": {)" + console_id_property + R"(,
            "max_width": {
                "type": "integer", "minimum": 64, "maximum": 3840, "default": 1280,
                "description": "Shrink the image to at most this many pixels wide."
            }
        }, "additionalProperties": false})"),
        [](const JsonValue& arguments_value){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const uint64_t console_id = resolve_console_id(arguments);
            McpToolResult result;
            result.content.emplace_back(
                take_screenshot(console_id, (size_t)get_integer_argument(arguments, "max_width"))
            );
            return result;
        }
    );

    tools.add_tool(
        "run_controller_commands",
        "Send commands to a console's controller, one after another, then return a screenshot. "
        "Each command lasts its duration_ms, and the next one starts right after it.\n"
        "The controller reads each command in its own format.\n"
        "- Pro Controller and Wired Controller: buttons to hold together, joined by commas, e.g. \"A\" or \"L,R\". "
        "The buttons are A B X Y L R ZL ZR + - Home Capture, and LJ and RJ (pressing a stick in). "
        "Up Down Left Right press the D-pad, and two of them make a diagonal, e.g. \"Up,Right\". "
        "Add |JSL:x:y or |JSR:x:y to tilt the left or right stick, with x and y from -1 to 1 "
        "(+x is right, +y is up), e.g. \"JSL:0:1\" walks forward and \"B|JSL:1:0\" runs right while holding B.\n"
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
        [&canceller](const JsonValue& arguments_value){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const std::vector<ControllerCommand> commands = read_controller_commands(arguments);
            const uint64_t console_id = resolve_console_id(arguments);
            const uint64_t controller_index = (uint64_t)get_integer_argument(arguments, "controller_index");
            play_controller_commands(console_id, controller_index, commands, canceller);

            McpToolResult result = McpToolResult::text(std::format(
                "Ran {} command{} on controller {} of console {}.",
                commands.size(), commands.size() == 1 ? "" : "s", controller_index, console_id
            ));
            if (!arguments.get_boolean_throw("screenshot")){
                return result;
            }
            canceller.wait_for(Milliseconds(get_integer_argument(arguments, "settle_ms")));
            result.content.emplace_back(take_screenshot(console_id, INPUT_TOOL_SCREENSHOT_WIDTH));
            return result;
        }
    );

    tools.add_tool(
        "get_logs",
        "Return the latest lines of SerialPrograms' log, oldest first: "
        "what the program did, connection problems and errors.",
        parse_json(R"({"type": "object", "properties": {
            "count": {
                "type": "integer", "minimum": 1, "maximum": 500, "default": 50,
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
        "Close SerialPrograms, as if the user closed its main window. "
        "This stops any running program and ends this MCP connection.",
        parse_json(no_arguments_schema),
        [close_serial_programs = std::move(close_app)](const JsonValue&){
            global_logger_tagged().log("[McpServer] An agent asked to close SerialPrograms.", COLOR_BLUE);
            close_serial_programs();
            return McpToolResult::text("SerialPrograms is closing.");
        }
    );
}



}
}
