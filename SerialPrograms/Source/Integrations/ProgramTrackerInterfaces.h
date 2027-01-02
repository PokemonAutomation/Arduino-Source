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
//  must make `to_json()` thread-safe: integrations call it from worker
//  threads. `load_json()` writes values and notifies listeners, so its
//  thread-safety needs the same care; callers refuse to call it while the
//  panel's program runs, because the option tree only disables widgets then.
class TrackablePanel{
public:
    virtual JsonValue to_json() const = 0;
    virtual void load_json(const JsonValue& json) = 0;
};


class TrackableConsole{
public:
    virtual VideoFeed& video_feed() noexcept = 0;
    virtual AudioFeed& audio_feed() noexcept = 0;
    virtual size_t controllers() const noexcept = 0;
    virtual ControllerSession& controller(size_t index) noexcept = 0;
};

class TrackableProgram{
public:
    virtual const std::string& identifier() const = 0;
    virtual WallClock last_state_change() const = 0;
    virtual ProgramState current_state() const = 0;
    virtual std::string current_stats() const = 0;

    //  Returns empty string on success. Otherwise returns error string.
    //  These return before the program is fully started or stopped.
    virtual std::string start_program() = 0;
    virtual std::string stop_program() = 0;
};




}
#endif
