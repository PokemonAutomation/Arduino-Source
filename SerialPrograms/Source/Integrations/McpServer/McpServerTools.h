/*  MCP Server Tools
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Implements MCP tools in SerialPrograms.
 *
 */

#ifndef PokemonAutomation_Integrations_McpServerTools_H
#define PokemonAutomation_Integrations_McpServerTools_H

#include <functional>
#include <string>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/Mcp/ToolRegistry.h"

namespace PokemonAutomation{
namespace Integration{


//  The usage notes sent to agents when they connect: how the tools fit
//  together and what the Switch's controls are.
extern const std::string MCP_TOOL_INSTRUCTIONS;


//  Registers SerialPrograms' MCP tools.
//
//  The controller tool
//  sends command strings that each controller reads in its own format
//  (`AbstractController::run_string_command()`). While a program runs on that
//  console, it refuses to run unless the program allows manual commands
//  (`AllowCommandsWhenRunning::ENABLE_COMMANDS`).
//
//    - logger: Where the tools log, e.g. when an agent closes the app.
//    - tool_scope: The scope that tool calls wait in, e.g. while controller
//      commands play out. "McpServerHost::stop()" cancels it, which ends those
//      waits at once. It must outlive the tools registered here.
//    - close_app: Callback for the "shutdown_app" tool call, which shuts down
//      the app. This callback must be safe to call from any thread.
void register_mcp_tools(
    Mcp::ToolRegistry& tools,
    Logger& logger,
    CancellableScope& tool_scope,
    std::function<void()> close_app
);


}
}
#endif
