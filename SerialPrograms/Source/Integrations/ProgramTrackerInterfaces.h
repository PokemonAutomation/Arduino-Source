/*  Program Tracker
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      A singleton class that keeps track of all live programs and handles.
 *  This allows Discord integration to safely interface with programs.
 *
 */

#ifndef PokemonAutomation_ProgramTrackerInterfaces_H
#define PokemonAutomation_ProgramTrackerInterfaces_H

#include "Common/Cpp/Time.h"
#include "CommonFramework/Globals.h"

namespace PokemonAutomation{

class VideoFeed;
class AudioFeed;
class ControllerSession;
class BotBaseHandle;


class TrackableConsole{
public:
    virtual VideoFeed& video_feed() noexcept = 0;
    virtual AudioFeed& audio_feed() noexcept = 0;
    virtual size_t controllers() const noexcept = 0;
    virtual ControllerSession& controller(size_t index) noexcept = 0;

    //  Call `begin_external_input()` before sending controller input from
    //  outside a program, e.g. from the MCP server, and `end_external_input()`
    //  once that input has played out. In between, the keyboard can't send
    //  input to the console's controllers, since it would cancel or replace
    //  the queued commands, and the window losing focus no longer cancels
    //  them. Calls can nest: the effect ends at the last `end_external_input()`.
    virtual void begin_external_input() = 0;
    virtual void end_external_input() = 0;
};

class TrackableProgram{
public:
    virtual const std::string& identifier() const = 0;
    virtual WallClock last_state_change() const = 0;
    virtual ProgramState current_state() const = 0;
    virtual std::string current_stats() const = 0;

    virtual void async_start() = 0;
    virtual void async_stop() = 0;
};




}
#endif
