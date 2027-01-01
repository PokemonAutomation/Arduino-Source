/*  MCP Server Host
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <format>
#include <memory>
#include <stdexcept>
#include <QApplication>
#include <QMetaObject>
#include <QTimer>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "CommonFramework/Globals.h"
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
    , m_logger(global_logger_raw(), "McpServer")
    , m_close_app(std::move(close_app))
    , m_mcp_server(
        m_logger,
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

    //  A cancelled scope stays cancelled, so each start makes a new scope. Clear
    //  the tools first: they refer to the old scope.
    m_tools.clear();
    m_tool_scope = std::make_unique<CancellableHolder<CancellableScope>>();
    register_mcp_tools(m_tools, m_logger, *m_tool_scope, m_close_app);

    m_http_server.start(
        LOOPBACK_ADDRESS, m_port,
        [this](const HttpServer::Request& request, HttpServer::Response& response, HttpServer::HandlerContext& context){
            m_mcp_server.handle(request, response, context);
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
        m_logger.log(error, COLOR_RED);
        return error;
    }
    m_logger.log("Listening at " + url(), COLOR_BLUE);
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
    //  The HTTP server can wait for a long controller command queue, blocking
    //  the server stopping.
    //  Use this `cancel()` to wake up waiting server thread and let it return
    //  immediately.
    m_tool_scope->cancel(std::make_exception_ptr(
        std::runtime_error("The MCP server is stopping, so this call ended early.")
    ));
    m_http_server.stop();
    m_logger.log("Stopped.", COLOR_BLUE);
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



namespace{

//  Close the entire app after a short delay. Called by the global server's
//  "shutdown_app" tool from the server's thread. The delay lets the tool's
//  reply reach the agent before the app stops the server.
void close_app_for_mcp_server(){
    QMetaObject::invokeMethod(
        qApp,
        []{
            const std::chrono::milliseconds reply_delay(500);
            QTimer::singleShot(reply_delay, qApp, []{ QApplication::closeAllWindows(); });
        },
        Qt::QueuedConnection
    );
}

//  The server of "global_mcp_server()": empty until
//  "set_up_global_mcp_server()" and after "shut_down_global_mcp_server()".
std::unique_ptr<McpServerHost>& global_mcp_server_ptr(){
    static std::unique_ptr<McpServerHost> server;
    return server;
}

}

void set_up_global_mcp_server(uint16_t port){
    global_mcp_server_ptr() = std::make_unique<McpServerHost>(port, close_app_for_mcp_server);
}
void shut_down_global_mcp_server(){
    //  The destructor stops the server.
    global_mcp_server_ptr().reset();
}
McpServerHost& global_mcp_server(){
    std::unique_ptr<McpServerHost>& server = global_mcp_server_ptr();
    if (!server){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "The MCP server is not set up.");
    }
    return *server;
}



}
}
