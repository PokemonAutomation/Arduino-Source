/*  MCP Server Host
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Runs SerialPrograms' MCP server, so that AI agents (Claude Code, Codex,
 *  ...) can see and control the Switch. It serves the tools of
 *  "McpServerTools.h" at http://127.0.0.1:<port>/mcp over the MCP protocol
 *  of "Common/Cpp/Mcp/McpServer.h".
 *
 */

#ifndef PokemonAutomation_Integrations_McpServerHost_H
#define PokemonAutomation_Integrations_McpServerHost_H

#include <cstdint>
#include <functional>
#include <string>
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/HttpServer/HttpServer.h"
#include "Common/Cpp/Mcp/McpServer.h"
#include "Common/Cpp/Mcp/ToolRegistry.h"
#include "McpServerTools.h"

namespace PokemonAutomation{
namespace Integration{


//  The port that the MCP server listens on unless the user picks another.
//  20545 is 0x5041, "PA" in ASCII. It is below the ports that operating
//  systems hand out to outgoing connections (from 32768 on Linux, from
//  49152 on macOS and Windows), so those never take it.
constexpr uint16_t MCP_SERVER_DEFAULT_PORT = 20545;


class McpServerHost : private AbstractHttpServer::Listener{
public:
    //  Given the port to listen on and the function that closes
    //  SerialPrograms, set up the server without starting it. The
    //  "shutdown_app" tool calls "close_app" from the server's handler thread.
    McpServerHost(uint16_t port, std::function<void()> close_app);
    ~McpServerHost();

    //  Start listening on 127.0.0.1 at the port given to the constructor, so
    //  only this computer can connect, and wait until the server is listening.
    //  Return an empty string on success or if the server is already running.
    //  Otherwise return the error, e.g. when another program uses the port.
    std::string start();

    //  Stop the server. This waits for a running tool call to finish.
    void stop();

    bool is_running() const;

    //  Return the URL that agents connect to, e.g. "http://127.0.0.1:20545/mcp".
    std::string url() const;


private:
    //  AbstractHttpServer::Listener
    virtual void on_listen_finished(const std::string& error_message) override;


private:
    const uint16_t m_port;
    //  Ends the waits of a tool call in progress when "stop()" is called.
    McpToolCanceller m_tool_canceller;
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


}
}
#endif
