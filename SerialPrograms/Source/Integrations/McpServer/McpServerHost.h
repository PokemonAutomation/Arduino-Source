/*  MCP Server Host
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Runs SerialPrograms' MCP server, so that AI agents can see and control
 *  the Switch. It serves the tools of "McpServerTools.h" at
 *  http://127.0.0.1:<port>/mcp over the MCP protocol
 *  of "Common/Cpp/Mcp/McpServer.h".
 *
 */

#ifndef PokemonAutomation_Integrations_McpServerHost_H
#define PokemonAutomation_Integrations_McpServerHost_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/HttpServer/HttpServer.h"
#include "Common/Cpp/Logging/TaggedLogger.h"
#include "Common/Cpp/Mcp/McpServer.h"
#include "Common/Cpp/Mcp/ToolRegistry.h"
#include "McpServerTools.h"

namespace PokemonAutomation{
namespace Integration{


//  20545 is 0x5041, "PA" in ASCII.
//  Out of range of OS assigned ports (>=32768 on Linux, >=49152 on macOS and Win)
constexpr uint16_t MCP_SERVER_DEFAULT_PORT = 20545;


class McpServerHost final : private AbstractHttpServer::Listener{
public:
    //  An MCP server to listen to the given port.
    //  Call `start()` to start the server.
    //    - close_app: callback func to implement the "shutdown_app" MCP tool call.
    McpServerHost(uint16_t port, std::function<void()> close_app);
    ~McpServerHost();

    //  Wait until the server is listening on 127.0.0.1:port.
    //  Return an empty string on success or if the server is already running.
    //  Otherwise return the error, e.g. when another program uses the port.
    std::string start();

    //  Stop the server. Will wait for a running tool call to finish.
    void stop();

    bool is_running() const;

    //  Return the URL that agents connect to, e.g. "http://127.0.0.1:20545/mcp".
    std::string url() const;


private:
    //  Override AbstractHttpServer::Listener
    virtual void on_listen_finished(const std::string& error_message) override;


private:
    const uint16_t m_port;
    //  Logs the server's messages with the tag "McpServer".
    TaggedLogger m_logger;
    //  Callback for the "shutdown_app" tool, kept to register the tools again
    //  on each "start()".
    std::function<void()> m_close_app;
    //  The scope that tool calls wait in. Each "start()" makes a new one and
    //  registers the tools with it, and "stop()" cancels it, which ends the
    //  waits of a tool call in progress.
    std::unique_ptr<CancellableHolder<CancellableScope>> m_tool_scope;
    Mcp::ToolRegistry m_tools;
    Mcp::McpServer m_mcp_server;
    HttpServer m_http_server;

    //  Guards the members below.
    mutable Mutex m_lock;
    //  Notified when "m_http_server" finishes starting.
    ConditionVariable m_listen_finished_cv;
    //  How many starts of "m_http_server" have finished, so "start()" can
    //  tell when its own start finished.
    uint64_t m_listen_finished_count = 0;
    //  The error of the last finished start; empty if it succeeded.
    std::string m_listen_error;
    bool m_running = false;
};


//  "main()" calls "set_up_global_mcp_server()" at launch, before the main
//  window, and "shut_down_global_mcp_server()" before the main window and its
//  panels go away, so that no tool call runs on them.

//  Create the global MCP server. Must be called before the main window
//  is built since the main window has UI to control the server.
void set_up_global_mcp_server(uint16_t port);

//  Stop the global MCP server. Must be called before the main window closes
//  so that no agent input reaches a console while it shuts down. Also must
//  be called before main() returns, ahead of the thread pool it uses is
//  destroyed.
void shut_down_global_mcp_server();

//  Return the global server. Throw `InternalProgramError` if it is not set up.
McpServerHost& global_mcp_server();


}
}
#endif
