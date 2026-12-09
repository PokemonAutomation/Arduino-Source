/*  MCP Server Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The tools that AI agents call through SerialPrograms' MCP server: see the
 *  Switch's screen, press buttons, move the sticks, start and stop the open
 *  program, read the log, and close SerialPrograms. "McpServerHost" serves
 *  them.
 *
 */

#ifndef PokemonAutomation_Integrations_McpServerTools_H
#define PokemonAutomation_Integrations_McpServerTools_H

#include <functional>
#include <string>
#include "Common/Cpp/Mcp/ToolRegistry.h"

namespace PokemonAutomation{
namespace Integration{


//  The usage notes sent to agents when they connect: how the tools fit
//  together and what the Switch's controls are.
extern const std::string MCP_TOOL_INSTRUCTIONS;


//  Add SerialPrograms' tools to "tools".
//
//  The tools reach the consoles of the panel open in the main window through
//  `ProgramTracker`, like the Discord integration does. Input tools use the
//  console's first controller, which must be a Pro Controller, and refuse to
//  run while a program runs on that console.
//
//  "close_app" closes SerialPrograms. The "shutdown_app" tool calls it on the
//  server's handler thread, so it must be safe to call from any thread.
void register_mcp_tools(Mcp::ToolRegistry& tools, std::function<void()> close_app);


}
}
#endif
