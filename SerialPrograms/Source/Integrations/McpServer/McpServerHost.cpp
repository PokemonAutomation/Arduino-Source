/*  MCP Server Host
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <format>
#include "CommonFramework/Globals.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "McpServerTools.h"
#include "McpServerHost.h"

namespace PokemonAutomation{
namespace Integration{

using namespace std::chrono_literals;

namespace{

//  "start()" gives up if the server is not listening after this long.
const std::chrono::milliseconds LISTEN_TIMEOUT = 5s;

//  The address the server listens on. Only this computer can reach it.
const char LOOPBACK_ADDRESS[] = "127.0.0.1";

}


McpServerHost::McpServerHost(uint16_t port, std::function<void()> close_app)
    : m_port(port)
    , m_mcp_server(
        global_logger_tagged(),
        m_tools,
        Mcp::McpServerConfig{
            .server_name = "pokemon-automation",
            .server_version = PROGRAM_VERSION,
            .instructions = MCP_TOOL_INSTRUCTIONS,
            .access_token = "",
            .localhost_only = true,
        }
    )
    , m_http_server(GlobalThreadPools::unlimited_normal())
{
    register_mcp_tools(m_tools, m_tool_canceller, std::move(close_app));
    //  MCP clients open a second connection while their first is still
    //  open, e.g. to send a request next to an event stream they try to
    //  open, so a busy server makes the next client wait instead of
    //  dropping it.
    m_http_server.set_busy_policy(AbstractServerSocket::BusyPolicy::QUEUE);
    m_http_server.add_listener(*this);
}
McpServerHost::~McpServerHost(){
    stop();
    m_http_server.remove_listener(*this);
}


std::string McpServerHost::start(){
    uint64_t finished_count_before;
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (m_running){
            return "";
        }
        finished_count_before = m_listen_finished_count;
    }

    m_tool_canceller.reset();
    m_http_server.start(
        LOOPBACK_ADDRESS, m_port,
        [this](const HttpServer::Request& request, HttpServer::Response& response, HttpServer::HandlerContext&){
            m_mcp_server.handle(request, response);
        }
    );

    std::string error;
    {
        std::unique_lock<Mutex> lg(m_lock);
        const bool finished = m_listen_finished_cv.wait_for(
            lg, LISTEN_TIMEOUT,
            [&]{ return m_listen_finished_count > finished_count_before; }
        );
        error = finished ? m_listen_error : "The server did not start listening in time.";
        m_running = error.empty();
    }

    if (!error.empty()){
        m_http_server.stop();
        error = std::format("Failed to start the MCP server on port {}: {}", m_port, error);
        global_logger_tagged().log("[McpServer] " + error, COLOR_RED);
        return error;
    }
    global_logger_tagged().log("[McpServer] Listening at " + url(), COLOR_BLUE);
    return "";
}
void McpServerHost::stop(){
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (!m_running){
            return;
        }
        m_running = false;
    }
    //  The HTTP server waits for the tool call in progress. Cut the call's
    //  waits short, so that is quick even during a long input.
    m_tool_canceller.cancel();
    m_http_server.stop();
    global_logger_tagged().log("[McpServer] Stopped.", COLOR_BLUE);
}
bool McpServerHost::is_running() const{
    std::lock_guard<Mutex> lg(m_lock);
    return m_running;
}
std::string McpServerHost::url() const{
    return std::format("http://{}:{}/mcp", LOOPBACK_ADDRESS, m_port);
}


void McpServerHost::on_listen_finished(const std::string& error_message){
    std::lock_guard<Mutex> lg(m_lock);
    m_listen_finished_count++;
    m_listen_error = error_message;
    m_listen_finished_cv.notify_all();
}



}
}
