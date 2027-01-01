/*  MCP Server
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The Model Context Protocol (MCP) over "Streamable HTTP", served at
 *  POST /mcp. Any MCP client (Claude Code, Claude Desktop, Codex, ...)
 *  can connect to it and call the tools in a "ToolRegistry". This class
 *  does the protocol; the tools themselves are registered by the host.
 *
 *  Protocol support:
 *  - The initialize handshake, protocol versions 2024-11-05 through
 *    2025-11-25. Newer clients that probe "server/discover"
 *    (protocol 2026-07-28) get "method not found" and fall back to the
 *    handshake.
 *  - Requests: initialize, ping, tools/list, tools/call, and JSON-RPC
 *    batches. Responses are plain JSON (no server-sent-event streams).
 *  - Notifications: "notifications/cancelled" tells the tool call it names
 *    to end early, see "ToolCallContext". It must come from the same
 *    session as that call. All others are accepted and ignored.
 *  - GET /mcp (a server-to-client event stream) is not offered: 405.
 *  - DELETE /mcp ends the session.
 *
 *  Security (the tools can press any button on the user's console):
 *  - Bearer token: when "McpServerConfig::access_token" is set, every
 *    request needs "Authorization: Bearer <token>".
 *  - DNS-rebinding protection: requests from web pages (with an Origin
 *    header) are rejected unless the origin is this machine, and in
 *    localhost-only mode the Host header must name this machine.
 *
 */

#ifndef PokemonAutomation_Common_Mcp_McpServer_H
#define PokemonAutomation_Common_Mcp_McpServer_H

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/HttpServer/AbstractHttpServer.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "ToolRegistry.h"

namespace PokemonAutomation{
namespace Mcp{


struct McpServerConfig{
    std::string server_name;      //  reported to clients in serverInfo.name
    std::string server_version;   //  reported to clients in serverInfo.version
    std::string instructions;     //  sent to clients in the initialize result
    std::string access_token;     //  empty = no authentication
    bool localhost_only = true;   //  check the Host header (see above)
};


class McpServer{
public:
    McpServer(Logger& logger, ToolRegistry& tools, McpServerConfig config);

    //  Handles one HTTP request; use as the "HttpServer" handler.
    //  Thread-safe: the HTTP server runs requests from different
    //  connections at the same time, and the sessions are under a lock.
    void handle(
        const AbstractHttpServer::Request& request,
        AbstractHttpServer::Response& response,
        const AbstractHttpServer::HandlerContext& context
    );

    //  Protocol versions accepted in initialize, newest first.
    static const std::vector<std::string>& supported_protocol_versions();

    size_t active_sessions() const;

private:
    //  Sets "response" and returns true if the request is not allowed.
    bool check_access(const AbstractHttpServer::Request& request, AbstractHttpServer::Response& response) const;

    //  Handles one JSON-RPC message. Returns the response body, or
    //  nullptr for a notification (which gets a 202, no body).
    //  "session_id" is empty if the client did not send one.
    std::string handle_message(
        const JsonValue& message,
        const std::string& session_id,
        const AbstractHttpServer::HandlerContext& connection,
        std::string& new_session_id
    );
    JsonValue handle_initialize(const JsonValue& params, std::string& new_session_id);
    //  Given the "params" of a "notifications/cancelled" from session
    //  "session_id", mark the running call it names as cancelled. Does nothing if
    //  that session has no such call, e.g. because it has just ended.
    void handle_cancelled(const JsonValue& params, const std::string& session_id);

private:
    //  A tool call that is running now. Adds itself to "m_running_calls" while it
    //  exists.
    class RunningCall;

    Logger& m_logger;
    ToolRegistry& m_tools;
    const McpServerConfig m_config;

    mutable Mutex m_lock;
    std::map<std::string, uint64_t> m_sessions;     //  session ID -> creation order
    uint64_t m_session_counter = 0;
    std::set<RunningCall*> m_running_calls;
};


}
}
#endif
