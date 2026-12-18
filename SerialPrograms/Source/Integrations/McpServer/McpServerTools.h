/*  MCP Server Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The tools that AI agents call through SerialPrograms' MCP server: see the
 *  Switch's screen, send commands to its controller, read the open program's
 *  state and the log, and close SerialPrograms. "McpServerHost" serves them.
 *
 */

#ifndef PokemonAutomation_Integrations_McpServerTools_H
#define PokemonAutomation_Integrations_McpServerTools_H

#include <functional>
#include <string>
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Mcp/ToolRegistry.h"
#include "Common/Cpp/Time.h"

namespace PokemonAutomation{
namespace Integration{


//  The usage notes sent to agents when they connect: how the tools fit
//  together and what the Switch's controls are.
extern const std::string MCP_TOOL_INSTRUCTIONS;


//  Lets "McpServerHost::stop()" end a tool call in progress at once. Tools
//  wait through this class, e.g. while their inputs play out on the Switch,
//  and every wait throws once "cancel()" is called. So stopping the server,
//  which waits for the call in progress, never waits out a minute-long input.
class McpToolCanceller{
public:
    //  Let waits run again, e.g. when the server starts.
    void reset();

    //  Make the wait in progress, and every later one until "reset()",
    //  throw `std::runtime_error`.
    void cancel();

    //  Wait until "deadline". Return at once if it has passed.
    //  Throw `std::runtime_error` if "cancel()" was called.
    void wait_until(WallClock deadline);

    //  Wait for "duration". Throw `std::runtime_error` if "cancel()" was called.
    void wait_for(Milliseconds duration);

private:
    Mutex m_lock;
    ConditionVariable m_cv;
    bool m_cancelled = false;
};


//  Add SerialPrograms' tools to "tools".
//
//  The tools reach the consoles of the program open in the main window through
//  `ProgramTracker`, like the Discord integration does. The controller tool
//  sends command strings that each controller reads in its own format
//  (`AbstractController::run_string_command()`), and refuses to run while a
//  program runs on that console.
//
//  The tools wait through "canceller", which must outlive "tools".
//
//  "close_app" closes SerialPrograms. The "shutdown_app" tool calls it on the
//  server's handler thread, so it must be safe to call from any thread.
void register_mcp_tools(
    Mcp::ToolRegistry& tools,
    McpToolCanceller& canceller,
    std::function<void()> close_app
);


}
}
#endif
