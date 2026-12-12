/*  MCP Server Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Each tool finds its console through `ProgramTracker`, which tracks the
 *  consoles of the panel open in the main window: a program's panel, or a
 *  panel like the Virtual Console. An agent usually has one console to work
 *  with, so "console_id" is optional in every tool.
 *
 *  Input tools send their inputs to the console's controller a little at a
 *  time, wait for them to play out, and by default return a screenshot taken
 *  a moment later. So the agent sees the result of its inputs in one call.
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
#include <optional>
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
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "Controllers/ControllerSession.h"
#include "Controllers/ControllerTypeStrings.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"
#include "Integrations/ProgramTracker.h"
#include "McpServerTools.h"

namespace PokemonAutomation{
namespace Integration{

using namespace std::chrono_literals;
using Mcp::McpContent;
using Mcp::McpToolResult;
using NintendoSwitch::Button;
using NintendoSwitch::DpadPosition;


const std::string MCP_TOOL_INSTRUCTIONS =
    "You control a Nintendo Switch through SerialPrograms (Pokemon Automation). "
    "A microcontroller acts as the Switch's controller, and a capture card shows the Switch's screen.\n"
    "\n"
    "- Call get_status first. It lists the open program, its consoles, and whether the program is running.\n"
    "- Call screenshot to see the screen. press_buttons and move_stick also return a screenshot, "
    "taken settle_ms after the inputs finish.\n"
    "- Input tools are refused while a program runs on the console. "
    "Call stop_program first if the user wants you to take over.\n"
    "- Menus usually need a short press (hold_ms 80) and 300 to 800 ms to animate. "
    "Walk by tilting a stick for a duration.\n"
    "- Switch controls: A confirms, B goes back, HOME opens the Home menu.\n"
    "- A black screen may mean that the Switch is asleep or that no capture card is selected. Ask the user.\n"
    "- Call shutdown_app only when the user asks you to close SerialPrograms.";


namespace{


//  The JPEG quality of screenshots: high enough to read small text.
const int SCREENSHOT_JPEG_QUALITY = 85;

//  Input tools return screenshots at most this wide.
const size_t INPUT_TOOL_SCREENSHOT_WIDTH = 1280;

//  The longest input sequence that one press_buttons or move_stick call may send.
const Milliseconds MAX_INPUT_DURATION = 60s;

//  Input tools send their inputs in pieces at most this long. Pieces in a row
//  with the same buttons and stick tilt stay one hold on the Switch.
const Milliseconds MAX_INPUT_PIECE = 500ms;

//  Input tools keep at most about this much input queued ahead of the Switch.
//  See `play_controller_input()`.
const Milliseconds INPUT_LOOKAHEAD = 1000ms;

//  With repeat above 1, press_buttons needs at least this much release
//  between presses: with none, the presses run together into one long press.
//  Games read the controller once per frame (1/60 s), so this spans 3 frames.
const Milliseconds MIN_RELEASE_BETWEEN_PRESSES = 50ms;

//  start_program and stop_program wait this long for the program to change state.
const Milliseconds PROGRAM_START_TIMEOUT = 5s;
const Milliseconds PROGRAM_STOP_TIMEOUT = 10s;

//  How often start_program and stop_program check the program's state.
const Milliseconds PROGRAM_STATE_POLL_INTERVAL = 100ms;


//  The button names that agents use, e.g. "A" or "ZL", mapped to the Pro
//  Controller's buttons. The D-pad is apart, in `DPAD_NAMES`.
const std::map<std::string, Button> BUTTON_NAME_TO_BUTTON{
    {"A",       NintendoSwitch::BUTTON_A},
    {"B",       NintendoSwitch::BUTTON_B},
    {"X",       NintendoSwitch::BUTTON_X},
    {"Y",       NintendoSwitch::BUTTON_Y},
    {"L",       NintendoSwitch::BUTTON_L},
    {"R",       NintendoSwitch::BUTTON_R},
    {"ZL",      NintendoSwitch::BUTTON_ZL},
    {"ZR",      NintendoSwitch::BUTTON_ZR},
    {"PLUS",    NintendoSwitch::BUTTON_PLUS},
    {"MINUS",   NintendoSwitch::BUTTON_MINUS},
    {"HOME",    NintendoSwitch::BUTTON_HOME},
    {"CAPTURE", NintendoSwitch::BUTTON_CAPTURE},
    {"LCLICK",  NintendoSwitch::BUTTON_LCLICK},
    {"RCLICK",  NintendoSwitch::BUTTON_RCLICK},
};

//  The D-pad direction names that agents use. Two of them pressed together,
//  like "DPAD_UP" and "DPAD_RIGHT", make a diagonal.
const std::vector<std::string> DPAD_NAMES{"DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT"};


//  One state of the Pro Controller that an input tool holds for a while.
struct ControllerInput{
    //  The buttons held down, e.g. `BUTTON_L | BUTTON_R`.
    Button buttons = NintendoSwitch::BUTTON_NONE;
    //  The D-pad direction held down.
    DpadPosition dpad = NintendoSwitch::DPAD_NONE;
    //  Each stick's tilt, from -1 to 1 on each axis. +x is right and +y is up.
    JoystickPosition left_joystick;
    JoystickPosition right_joystick;
};

//  One stretch of an input tool's inputs: the tool's controller input held
//  ("pressed" is true), or nothing held between presses, for "duration".
struct InputPiece{
    bool pressed = false;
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


//  Given a tool's arguments, return the ID of the console to use: the
//  "console_id" argument, or the only open console if it is absent.
//  Throw `std::runtime_error` if no console is open, if several are open and
//  "console_id" is absent, or if no console has that ID.
uint64_t resolve_console_id(const JsonObject& arguments){
    std::map<uint64_t, std::optional<uint64_t>> console_to_program = ProgramTracker::instance().all_consoles();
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
        throw std::runtime_error(
            "No console is open. Ask the user to open a program or the Virtual Console in SerialPrograms."
        );
    }
    if (console_to_program.size() > 1){
        throw std::runtime_error("Several consoles are open. Pass console_id; get_status lists them.");
    }
    return console_to_program.begin()->first;
}


//  Given a tool's arguments, return the ID of the program to use: the
//  "program_id" argument, or the only open program if it is absent.
//  Throw `std::runtime_error` if there is no such program.
uint64_t resolve_program_id(const JsonObject& arguments){
    std::map<uint64_t, ProgramTrackingState> programs = ProgramTracker::instance().all_programs();
    if (arguments.get_value("program_id") != nullptr){
        uint64_t program_id = (uint64_t)get_integer_argument(arguments, "program_id");
        if (!programs.contains(program_id)){
            throw std::runtime_error(std::format(
                "No program has ID {}. Call get_status to see the open program.", program_id
            ));
        }
        return program_id;
    }
    if (programs.empty()){
        throw std::runtime_error("No program is open. Ask the user to open one in SerialPrograms.");
    }
    if (programs.size() > 1){
        throw std::runtime_error("Several programs are open. Pass program_id; get_status lists them.");
    }
    return programs.begin()->first;
}


//  Given a console ID, throw `std::runtime_error` if a program is running on
//  that console: the program's inputs and the agent's would mix.
void throw_if_program_running(uint64_t console_id){
    ProgramTracker& tracker = ProgramTracker::instance();
    std::map<uint64_t, std::optional<uint64_t>> console_to_program = tracker.all_consoles();
    auto console_iter = console_to_program.find(console_id);
    if (console_iter == console_to_program.end() || !console_iter->second.has_value()){
        return;
    }
    const uint64_t program_id = console_iter->second.value();
    std::map<uint64_t, ProgramTrackingState> programs = tracker.all_programs();
    auto program_iter = programs.find(program_id);
    if (program_iter == programs.end()){
        return;
    }
    const ProgramState state = program_iter->second.state;
    if (state == ProgramState::RUNNING || state == ProgramState::STOPPING){
        throw std::runtime_error(std::format(
            "Program {} is {} on console {}. Call stop_program first, or wait for it to finish.",
            program_id, program_state_name(state), console_id
        ));
    }
}


//  Given a program ID, wait up to "timeout" for the program to reach
//  "target_state", and return the state it is in at the end.
//  Throw `std::runtime_error` if the program closes meanwhile, or if
//  "canceller" cancels the wait.
ProgramState wait_for_program_state(
    uint64_t program_id,
    ProgramState target_state,
    Milliseconds timeout,
    McpToolCanceller& canceller
){
    const WallClock deadline = current_time() + timeout;
    while (true){
        std::map<uint64_t, ProgramTrackingState> programs = ProgramTracker::instance().all_programs();
        auto iter = programs.find(program_id);
        if (iter == programs.end()){
            throw std::runtime_error(std::format("Program {} was closed.", program_id));
        }
        const ProgramState state = iter->second.state;
        if (state == target_state || current_time() >= deadline){
            return state;
        }
        canceller.wait_for(PROGRAM_STATE_POLL_INTERVAL);
    }
}


//  Given whether each D-pad direction is held, return the D-pad position.
//  Throw `std::runtime_error` for opposite directions, like up with down.
DpadPosition to_dpad_position(bool up, bool down, bool left, bool right){
    if ((up && down) || (left && right)){
        throw std::runtime_error("Opposite D-pad directions can't be pressed together.");
    }
    if (up){
        return right ? NintendoSwitch::DPAD_UP_RIGHT : left ? NintendoSwitch::DPAD_UP_LEFT : NintendoSwitch::DPAD_UP;
    }
    if (down){
        return right ? NintendoSwitch::DPAD_DOWN_RIGHT : left ? NintendoSwitch::DPAD_DOWN_LEFT : NintendoSwitch::DPAD_DOWN;
    }
    return right ? NintendoSwitch::DPAD_RIGHT : left ? NintendoSwitch::DPAD_LEFT : NintendoSwitch::DPAD_NONE;
}


//  Given the arguments of press_buttons or move_stick, return the controller
//  input to hold:
//  - the buttons in "buttons", e.g. ["L", "R"] or ["DPAD_UP", "DPAD_RIGHT"],
//  - for move_stick, the stick in "stick" tilted to ("x", "y").
//  The tool's schema already limits "buttons" to the known names.
//  Throw `std::runtime_error` for opposite D-pad directions.
ControllerInput read_controller_input(const JsonObject& arguments){
    ControllerInput input;
    bool dpad_up = false;
    bool dpad_down = false;
    bool dpad_left = false;
    bool dpad_right = false;
    const JsonArray* button_names = arguments.get_array("buttons");
    if (button_names != nullptr){
        for (const JsonValue& button_name_value : *button_names){
            const std::string& button_name = button_name_value.to_string_throw();
            auto iter = BUTTON_NAME_TO_BUTTON.find(button_name);
            if (iter != BUTTON_NAME_TO_BUTTON.end()){
                input.buttons |= iter->second;
            }
            dpad_up |= button_name == "DPAD_UP";
            dpad_down |= button_name == "DPAD_DOWN";
            dpad_left |= button_name == "DPAD_LEFT";
            dpad_right |= button_name == "DPAD_RIGHT";
        }
    }
    input.dpad = to_dpad_position(dpad_up, dpad_down, dpad_left, dpad_right);

    const std::string* stick = arguments.get_string("stick");
    if (stick != nullptr){
        JoystickPosition tilt(arguments.get_double_throw("x"), arguments.get_double_throw("y"));
        if (*stick == "right"){
            input.right_joystick = tilt;
        }else{
            input.left_joystick = tilt;
        }
    }
    return input;
}


//  Given how long each press holds the input, how long to hold nothing after
//  each press, and how many presses to make, return the presses as pieces at
//  most MAX_INPUT_PIECE long, e.g. hold 1200 ms, release 0 ms, repeat 1 gives
//  pressed pieces of 500, 500 and 200 ms.
std::vector<InputPiece> split_into_pieces(Milliseconds hold, Milliseconds release, int64_t repeat){
    std::vector<InputPiece> pieces;
    auto add_pieces = [&pieces](bool pressed, Milliseconds duration){
        while (duration > 0ms){
            const Milliseconds piece_duration = std::min(duration, MAX_INPUT_PIECE);
            pieces.emplace_back(InputPiece{pressed, piece_duration});
            duration -= piece_duration;
        }
    };
    for (int64_t press = 0; press < repeat; press++){
        add_pieces(true, hold);
        add_pieces(false, release);
    }
    return pieces;
}


//  While alive, keep console "console_id" in external-input mode, so the
//  keyboard and the window losing focus leave the queued MCP inputs alone. See
//  `TrackableConsole::begin_external_input()`.
//  The constructor throws `std::runtime_error` if the console is not found. If
//  the console closes first, the destructor does nothing.
class ExternalInputScope{
public:
    explicit ExternalInputScope(uint64_t console_id)
        : m_console_id(console_id)
    {
        const std::string error = ProgramTracker::instance().run_on_console(
            console_id,
            [](TrackableConsole& console){ console.begin_external_input(); }
        );
        if (!error.empty()){
            throw std::runtime_error(error);
        }
    }
    ~ExternalInputScope(){
        ProgramTracker::instance().run_on_console(
            m_console_id,
            [](TrackableConsole& console){ console.end_external_input(); }
        );
    }
    ExternalInputScope(const ExternalInputScope&) = delete;
    void operator=(const ExternalInputScope&) = delete;

private:
    const uint64_t m_console_id;
};


//  Given a console ID, a controller input and the pieces of time to hold it
//  (from `split_into_pieces()`), send them to the console's first controller
//  and wait until they have played out.
//
//  The console stays in external-input mode (`ExternalInputScope`) for the
//  whole call. Without it, the user switching to another window cancels the
//  queued inputs, and the keyboard would replace them.
//
//  The pieces go out in batches that keep at most INPUT_LOOKAHEAD queued ahead
//  of the Switch:
//  - Sending blocks while the controller's command queue is full, and it runs
//    while the tracker's lock and the controller's lock are held. Short
//    batches never fill the queue, so the main window, which also takes those
//    locks, never waits on them for long.
//  - Before each batch, the console is checked for a running program. A
//    program the user starts meanwhile runs after at most INPUT_LOOKAHEAD of
//    the agent's inputs: starting a program does not clear inputs that are
//    already queued.
//  - "canceller" can end the call between batches.
//
//  Throw `std::runtime_error` if the console closes, a program runs on it,
//  its controller input is turned off, its first controller can't take the
//  inputs, or "canceller" cancels the call. The message says how much of the
//  inputs was sent if the error comes partway.
void play_controller_input(
    uint64_t console_id,
    const ControllerInput& input,
    const std::vector<InputPiece>& pieces,
    McpToolCanceller& canceller
){
    Milliseconds total_duration(0);
    for (const InputPiece& piece : pieces){
        total_duration += piece.duration;
    }

    //  When the inputs sent so far will have played out.
    WallClock queued_until = current_time();
    Milliseconds sent_duration(0);
    size_t next_piece = 0;
    try{
        ExternalInputScope external_input(console_id);
        while (next_piece < pieces.size()){
            //  Send the next batch once less than half of INPUT_LOOKAHEAD is queued.
            canceller.wait_until(queued_until - INPUT_LOOKAHEAD / 2);
            throw_if_program_running(console_id);

            //  "try_run()" skips the function, and reports no error, when the
            //  user turned off the controller's input.
            bool controller_took_inputs = false;
            std::string controller_error;
            std::string console_error = ProgramTracker::instance().run_on_console(
                console_id,
                [&](TrackableConsole& console){
                    if (console.controllers() == 0){
                        controller_error = "This console has no controller.";
                        return;
                    }
                    controller_error = console.controller(0).try_run<NintendoSwitch::ProController>(
                        [&](NintendoSwitch::ProController& controller){
                            controller_took_inputs = true;
                            const WallClock now = current_time();
                            queued_until = std::max(queued_until, now);
                            do{
                                const InputPiece& piece = pieces[next_piece];
                                if (piece.pressed){
                                    controller.issue_full_controller_state(
                                        nullptr, true, piece.duration,
                                        input.buttons, input.dpad,
                                        input.left_joystick, input.right_joystick
                                    );
                                }else{
                                    controller.issue_nop(nullptr, piece.duration);
                                }
                                queued_until += piece.duration;
                                sent_duration += piece.duration;
                                next_piece++;
                            }while (next_piece < pieces.size() && queued_until - now < INPUT_LOOKAHEAD);
                        }
                    );
                }
            );
            if (!console_error.empty()){
                throw std::runtime_error(console_error);
            }
            if (controller_error.find("Incompatible controller type") != std::string::npos){
                throw std::runtime_error(
                    "The console's first controller is not a Pro Controller. "
                    "The MCP tools support only the Pro Controller."
                );
            }
            if (!controller_error.empty()){
                throw std::runtime_error("The controller can't take the inputs: " + controller_error);
            }
            if (!controller_took_inputs){
                throw std::runtime_error(std::format(
                    "Input is turned off for console {}'s controller. Ask the user to check the box "
                    "next to the controller in SerialPrograms, then try again.",
                    console_id
                ));
            }
        }
        canceller.wait_until(queued_until);
    }catch (const std::runtime_error& error){
        if (sent_duration == 0ms){
            throw;
        }
        throw std::runtime_error(std::format(
            "The inputs stopped partway: {} of {} ms were sent. {}",
            sent_duration.count(), total_duration.count(), error.what()
        ));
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
    std::string jpeg_base64;
    base64_encode(jpeg_base64, std::string(jpeg_bytes.begin(), jpeg_bytes.end()));
    return jpeg_base64;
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


//  Given the arguments of press_buttons or move_stick, send the input through
//  the console, wait for it to play out, and return the tool's result:
//  "summary", plus a screenshot if the "screenshot" argument asks for one.
//  Throw `std::runtime_error` if the inputs can't be sent, or if "canceller"
//  cancels the call.
McpToolResult run_input_tool(
    const JsonObject& arguments,
    Milliseconds hold,
    Milliseconds release,
    int64_t repeat,
    std::string summary,
    McpToolCanceller& canceller
){
    const Milliseconds input_duration = (hold + release) * repeat;
    if (input_duration > MAX_INPUT_DURATION){
        throw std::runtime_error(std::format(
            "The inputs would take {} ms. One call may take at most {} ms.",
            input_duration.count(), MAX_INPUT_DURATION.count()
        ));
    }
    const ControllerInput input = read_controller_input(arguments);
    const uint64_t console_id = resolve_console_id(arguments);
    play_controller_input(console_id, input, split_into_pieces(hold, release, repeat), canceller);

    McpToolResult result = McpToolResult::text(std::move(summary));
    if (!arguments.get_boolean_throw("screenshot")){
        return result;
    }
    canceller.wait_for(Milliseconds(get_integer_argument(arguments, "settle_ms")));
    result.content.emplace_back(take_screenshot(console_id, INPUT_TOOL_SCREENSHOT_WIDTH));
    return result;
}


//  Given a console ID and the program that owns it, if any, return a line
//  about the console for get_status, e.g.
//  "Console 3 (program 2): video 1920x1080, Pro Controller ready".
std::string describe_console(uint64_t console_id, const std::optional<uint64_t>& program_id){
    std::string description = program_id.has_value()
        ? std::format("Console {} (program {})", console_id, program_id.value())
        : std::format("Console {} (no program)", console_id);
    std::string error = ProgramTracker::instance().run_on_console(
        console_id,
        [&](TrackableConsole& console){
            std::shared_ptr<const ImageRGB32> frame = console.video_feed().snapshot().frame;
            description += frame != nullptr && *frame
                ? std::format(": video {}x{}", frame->width(), frame->height())
                : std::string(": no video");
            if (console.controllers() == 0){
                description += ", no controller";
                return;
            }
            ControllerSession& controller = console.controller(0);
            description += ", " + CONTROLLER_TYPE_STRINGS.get_string(controller.controller_type());
            description += controller.ready() ? " ready" : " not ready";
        }
    );
    if (!error.empty()){
        description += ": closed";
    }
    return description;
}


//  Return the get_status text: SerialPrograms' version, the open programs and
//  their states, and each console's video and controller.
std::string describe_status(){
    ProgramTracker& tracker = ProgramTracker::instance();
    std::map<uint64_t, ProgramTrackingState> programs = tracker.all_programs();
    std::map<uint64_t, std::optional<uint64_t>> console_to_program = tracker.all_consoles();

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
        status += "- None. Ask the user to open a program or the Virtual Console in SerialPrograms.\n";
    }
    for (const auto& [console_id, program_id] : console_to_program){
        status += "- " + describe_console(console_id, program_id) + "\n";
    }
    status += "\nInput tools use each console's first controller.";
    return status;
}


//  Return the JSON schema text of the "buttons" argument, listing every
//  button and D-pad name.
std::string make_buttons_schema(const std::string& description){
    JsonArray button_names;
    for (const auto& item : BUTTON_NAME_TO_BUTTON){
        button_names.push_back(item.first);
    }
    for (const std::string& dpad_name : DPAD_NAMES){
        button_names.push_back(dpad_name);
    }
    JsonObject item_schema;
    item_schema["type"] = "string";
    item_schema["enum"] = std::move(button_names);
    JsonObject schema;
    schema["type"] = "array";
    schema["minItems"] = 1;
    schema["items"] = std::move(item_schema);
    schema["description"] = description;
    return schema.dump(-1);
}

//  Given the "buttons" argument, e.g. ["L", "R"], return the names joined for
//  a message, e.g. "L + R".
std::string join_button_names(const JsonArray& buttons){
    std::string ret;
    for (const JsonValue& button : buttons){
        if (!ret.empty()){
            ret += " + ";
        }
        ret += button.to_string_throw();
    }
    return ret;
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
    const std::string program_id_property = R"("program_id": {
        "type": "integer", "minimum": 1,
        "description": "The program to use, from get_status. Omit it when only one program is open."
    })";
    const std::string no_arguments_schema = R"({"type": "object", "properties": {}, "additionalProperties": false})";

    tools.add_tool(
        "get_status",
        "List the open program and its consoles: the program's state and stats, "
        "and each console's video and controller.",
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
        "press_buttons",
        "Press buttons together, optionally several times, e.g. [\"A\"] to confirm "
        "or [\"DPAD_DOWN\"] with repeat 3 to move down a menu three times.",
        parse_json(R"({"type": "object", "properties": {
            "buttons": )" + make_buttons_schema(
                "The buttons to press together, e.g. [\"A\"] or [\"L\", \"R\"]. "
                "Two D-pad directions make a diagonal."
            ) + R"(,
            "hold_ms": {
                "type": "integer", "minimum": 1, "maximum": 10000, "default": 80,
                "description": "How long to hold the buttons in each press."
            },
            "release_ms": {
                "type": "integer", "minimum": 0, "maximum": 10000, "default": 300,
                "description": "How long to wait after each press before the next one. At least 50 when repeat is above 1."
            },
            "repeat": {
                "type": "integer", "minimum": 1, "maximum": 100, "default": 1,
                "description": "How many times to press."
            },
            )" + console_id_property + "," + screenshot_property + "," + settle_ms_property + R"(
        }, "required": ["buttons"], "additionalProperties": false})"),
        [&canceller](const JsonValue& arguments_value){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const int64_t repeat = get_integer_argument(arguments, "repeat");
            const Milliseconds release(get_integer_argument(arguments, "release_ms"));
            if (repeat > 1 && release < MIN_RELEASE_BETWEEN_PRESSES){
                throw std::runtime_error(std::format(
                    "release_ms must be at least {} when repeat is above 1. "
                    "With less, the presses run together into one long press.",
                    MIN_RELEASE_BETWEEN_PRESSES.count()
                ));
            }
            std::string summary = "Pressed " + join_button_names(arguments.get_array_throw("buttons"));
            summary += repeat == 1 ? std::string(".") : std::format(" {} times.", repeat);
            return run_input_tool(
                arguments,
                Milliseconds(get_integer_argument(arguments, "hold_ms")),
                release,
                repeat,
                std::move(summary),
                canceller
            );
        }
    );

    tools.add_tool(
        "move_stick",
        "Tilt a stick for a while, optionally while holding buttons: "
        "walk, move a cursor, or turn the camera.",
        parse_json(R"({"type": "object", "properties": {
            "stick": {
                "type": "string", "enum": ["left", "right"], "default": "left",
                "description": "The left stick usually moves the character; the right stick turns the camera."
            },
            "x": {
                "type": "number", "minimum": -1, "maximum": 1,
                "description": "Horizontal tilt: -1 is full left, 1 is full right."
            },
            "y": {
                "type": "number", "minimum": -1, "maximum": 1,
                "description": "Vertical tilt: -1 is full down, 1 is full up."
            },
            "duration_ms": {
                "type": "integer", "minimum": 1, "maximum": 60000, "default": 500,
                "description": "How long to hold the stick."
            },
            "buttons": )" + make_buttons_schema(
                "Buttons to hold at the same time, e.g. [\"B\"] to run in many games."
            ) + ",\n" + console_id_property + "," + screenshot_property + "," + settle_ms_property + R"(
        }, "required": ["x", "y"], "additionalProperties": false})"),
        [&canceller](const JsonValue& arguments_value){
            const JsonObject& arguments = arguments_value.to_object_throw();
            const Milliseconds duration(get_integer_argument(arguments, "duration_ms"));
            const JsonArray* held_buttons = arguments.get_array("buttons");
            std::string summary = std::format(
                "Held the {} stick at ({}, {}) for {} ms{}.",
                arguments.get_string_throw("stick"),
                arguments.get_double_throw("x"),
                arguments.get_double_throw("y"),
                duration.count(),
                held_buttons == nullptr ? "" : " while holding " + join_button_names(*held_buttons)
            );
            return run_input_tool(arguments, duration, 0ms, 1, std::move(summary), canceller);
        }
    );

    tools.add_tool(
        "start_program",
        "Start the open program, as if the user clicked its Start button. "
        "It then controls the Switch until it finishes or stop_program is called.",
        parse_json(R"({"type": "object", "properties": {)" + program_id_property + R"(}, "additionalProperties": false})"),
        [&canceller](const JsonValue& arguments_value){
            const uint64_t program_id = resolve_program_id(arguments_value.to_object_throw());
            std::string error = ProgramTracker::instance().start_program(program_id);
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            const ProgramState state = wait_for_program_state(
                program_id, ProgramState::RUNNING, PROGRAM_START_TIMEOUT, canceller
            );
            if (state != ProgramState::RUNNING){
                return McpToolResult::error(std::format(
                    "Program {} is still {}. Call get_logs to see why it did not start.",
                    program_id, program_state_name(state)
                ));
            }
            return McpToolResult::text(std::format("Program {} is running.", program_id));
        }
    );

    tools.add_tool(
        "stop_program",
        "Stop the running program, as if the user clicked its Stop button.",
        parse_json(R"({"type": "object", "properties": {)" + program_id_property + R"(}, "additionalProperties": false})"),
        [&canceller](const JsonValue& arguments_value){
            const uint64_t program_id = resolve_program_id(arguments_value.to_object_throw());
            std::string error = ProgramTracker::instance().stop_program(program_id);
            if (!error.empty()){
                throw std::runtime_error(error);
            }
            const ProgramState state = wait_for_program_state(
                program_id, ProgramState::STOPPED, PROGRAM_STOP_TIMEOUT, canceller
            );
            return McpToolResult::text(std::format("Program {} is {}.", program_id, program_state_name(state)));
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
