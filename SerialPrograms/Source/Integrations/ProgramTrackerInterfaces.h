/*  Program Tracker Interfaces
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      Interfaces for the entities that PanelTracker tracks: panels,
 *  consoles, and programs. This allows Discord integration and the MCP
 *  server to safely interface with them.
 *
 */

#ifndef PokemonAutomation_ProgramTrackerInterfaces_H
#define PokemonAutomation_ProgramTrackerInterfaces_H

#include <string>
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/Globals.h"

namespace PokemonAutomation{

class VideoFeed;
class AudioFeed;
class ControllerSession;
class BotBaseHandle;


//  Panel-level configuration interface. A panel owns its sessions, so this
//  exposes the panel's configuration JSON to the integrations. Implementors
//  must make `to_json()` thread-safe: integrations call it from worker threads.
class TrackablePanel{
public:
    virtual JsonValue to_json() const = 0;
};


class TrackableConsole{
public:
    virtual VideoFeed& video_feed() noexcept = 0;
    virtual AudioFeed& audio_feed() noexcept = 0;
    virtual size_t controllers() const noexcept = 0;
    virtual ControllerSession& controller(size_t index) noexcept = 0;
};


//  Whether a program's last run succeeded or not.
//  When a program starts, this enum will be reset to `NO_OUTCOME`.
//  This is different than `ProgramState`, which describes what the program is currently doing, e.g. running or stopped.
enum class ProgramOutcomeType{
    //  The program has not been started since its panel was opened, or it is
    //  still running now.
    NO_OUTCOME,
    //  The program finished on its own without failure or interruption.
    FINISHED,
    //  An error ended the program.
    FAILED,
    //  Someone stopped the program, e.g. with the Stop button.
    STOPPED,
};

//  How a program's last run ended, with its message.
struct LastProgramOutcome{
    ProgramOutcomeType outcome = ProgramOutcomeType::NO_OUTCOME;
    //  The error of a failed run, or the message that a program finished with.
    //  May be empty unless the run failed.
    std::string message;
};


class TrackableProgram{
public:
    virtual const std::string& identifier() const = 0;
    virtual WallClock last_state_change() const = 0;
    virtual ProgramState current_state() const = 0;
    virtual std::string current_stats() const = 0;
    //  Return the state, and store how the last run ended in "last_outcome": it is
    //  NO_OUTCOME before the first run and while the program is running.
    //  Both are read at the same moment, so they always fit together. E.g. STOPPED
    //  with NO_OUTCOME means that the program was never started.
    virtual ProgramState state_and_last_outcome(LastProgramOutcome& last_outcome) const = 0;

    //  Returns empty string on success. Otherwise returns error string.
    //  These return before the program is fully started or stopped.
    virtual std::string start_program() = 0;
    virtual std::string stop_program() = 0;
};




}
#endif
