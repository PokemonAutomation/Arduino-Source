/*  MCP Server
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <random>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "JsonRpc.h"
#include "McpServer.h"

namespace PokemonAutomation{
namespace Mcp{

namespace{

const size_t MAX_SESSIONS = 64;


std::string to_lower(std::string text){
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c){
        return (char)std::tolower(c);
    });
    return text;
}

//  "localhost:8765" -> "localhost", "[::1]:8765" -> "[::1]", "127.0.0.1" -> "127.0.0.1"
std::string host_without_port(const std::string& host){
    if (host.starts_with("[")){
        size_t end = host.find(']');
        return end == std::string::npos ? host : host.substr(0, end + 1);
    }
    size_t colon = host.find(':');
    return colon == std::string::npos ? host : host.substr(0, colon);
}

bool is_local_host_name(const std::string& host){
    std::string name = to_lower(host_without_port(host));
    return name == "localhost" || name == "127.0.0.1" || name == "[::1]";
}

//  Compare without an early exit, so response timing doesn't reveal the token.
bool constant_time_equals(const std::string& a, const std::string& b){
    if (a.size() != b.size()){
        return false;
    }
    unsigned char diff = 0;
    for (size_t c = 0; c < a.size(); c++){
        diff |= (unsigned char)(a[c] ^ b[c]);
    }
    return diff == 0;
}

std::string random_hex(size_t bytes){
    static Mutex lock;
    static std::mt19937_64 rng(std::random_device{}());
    std::lock_guard<Mutex> lg(lock);
    const char* digits = "0123456789abcdef";
    std::string ret;
    for (size_t c = 0; c < bytes; c++){
        uint8_t byte = (uint8_t)(rng() & 0xff);
        ret += digits[byte >> 4];
        ret += digits[byte & 15];
    }
    return ret;
}

JsonValue to_json(const McpToolResult& result){
    JsonArray content;
    for (const McpContent& block : result.content){
        if (block.type == McpContent::Type::IMAGE){
            JsonObject entry;
            entry["type"] = JsonValue(std::string("image"));
            entry["data"] = JsonValue(block.base64_data);
            entry["mimeType"] = JsonValue(block.mime_type);
            content.push_back(JsonValue(std::move(entry)));
        }else{
            JsonObject entry;
            entry["type"] = JsonValue(std::string("text"));
            entry["text"] = JsonValue(block.text);
            content.push_back(JsonValue(std::move(entry)));
        }
    }
    JsonObject ret;
    ret["content"] = JsonValue(std::move(content));
    ret["isError"] = JsonValue(result.is_error);
    return JsonValue(std::move(ret));
}

void json_response(AbstractHttpServer::Response& response, int status, const std::string& body){
    response.status = status;
    response.headers.emplace_back("Content-Type", std::string("application/json"));
    response.body = body;
    response.connection_close = true;
}

void text_response(AbstractHttpServer::Response& response, int status, const std::string& body){
    response.status = status;
    response.headers.emplace_back("Content-Type", std::string("text/plain"));
    response.body = body;
    response.connection_close = true;
}

}


const std::vector<std::string>& McpServer::supported_protocol_versions(){
    static const std::vector<std::string> versions{
        "2025-11-25",
        "2025-06-18",
        "2025-03-26",
        "2024-11-05",
    };
    return versions;
}


McpServer::McpServer(Logger& logger, ToolRegistry& tools, McpServerConfig config)
    : m_logger(logger)
    , m_tools(tools)
    , m_config(std::move(config))
{}

size_t McpServer::active_sessions() const{
    std::lock_guard<Mutex> lg(m_lock);
    return m_sessions.size();
}


bool McpServer::check_access(const AbstractHttpServer::Request& request, AbstractHttpServer::Response& response) const{
    //  A web page can make the browser send requests here. Browsers always
    //  send Origin with those; MCP clients generally don't send one at all.
    const std::string& origin = request.header("origin");
    if (!origin.empty()){
        size_t scheme_end = origin.find("://");
        std::string host = scheme_end == std::string::npos ? "" : origin.substr(scheme_end + 3);
        if (!is_local_host_name(host)){
            m_logger.log("Rejected request from web origin: " + origin, COLOR_RED);
            text_response(response, 403, "Requests from web pages are not allowed.\n");
            return true;
        }
    }

    //  DNS rebinding: a remote site's domain resolving to 127.0.0.1 still
    //  carries that domain in the Host header.
    const std::string& host = request.header("host");
    if (m_config.localhost_only && !host.empty() && !is_local_host_name(host)){
        m_logger.log("Rejected request for host: " + host, COLOR_RED);
        text_response(response, 403, "Invalid Host header.\n");
        return true;
    }

    if (!m_config.access_token.empty()){
        const std::string& authorization = request.header("authorization");
        if (!constant_time_equals(authorization, "Bearer " + m_config.access_token)){
            m_logger.log("Rejected request without a valid access token", COLOR_RED);
            json_response(response, 401, JsonRpc::error_response(
                JsonValue(), int(JsonRpcError::INVALID_REQUEST),
                "Missing or wrong access token. Send \"Authorization: Bearer <token>\"."
            ));
            return true;
        }
    }
    return false;
}


class McpServer::RunningCall final : public ToolCallContext{
public:
    RunningCall(
        McpServer& server,
        const std::string& session_id,
        const JsonValue& request_id,
        const AbstractHttpServer::HandlerContext& connection
    )
        : m_server(server)
        , m_session_id(session_id)
        , m_request_id(request_id)
        , m_connection(connection)
    {
        std::lock_guard<Mutex> lg(m_server.m_lock);
        m_server.m_running_calls.insert(this);
    }
    ~RunningCall(){
        std::lock_guard<Mutex> lg(m_server.m_lock);
        m_server.m_running_calls.erase(this);
    }

    bool is(const std::string& session_id, const JsonValue& request_id) const{
        return m_session_id == session_id && m_request_id == request_id;
    }
    void cancel(){
        m_cancelled.store(true, std::memory_order_release);
    }
    virtual bool client_is_waiting() const override{
        return !m_cancelled.load(std::memory_order_acquire) && m_connection.connection_alive();
    }

private:
    McpServer& m_server;
    const std::string& m_session_id;
    const JsonValue& m_request_id;
    const AbstractHttpServer::HandlerContext& m_connection;
    std::atomic<bool> m_cancelled{false};
};


void McpServer::handle(
    const AbstractHttpServer::Request& request,
    AbstractHttpServer::Response& response,
    const AbstractHttpServer::HandlerContext& context
){
    if (request.path != "/mcp" && request.path != "/mcp/"){
        text_response(response, 404, "Not found. The MCP endpoint is /mcp.\n");
        return;
    }
    if (check_access(request, response)){
        return;
    }

    const std::string& session_id = request.header("mcp-session-id");

    if (request.method == "DELETE"){
        std::lock_guard<Mutex> lg(m_lock);
        if (session_id.empty() || m_sessions.erase(session_id) == 0){
            text_response(response, 404, "Session not found.\n");
            return;
        }
        text_response(response, 200, "Session ended.\n");
        return;
    }
    if (request.method != "POST"){
        //  GET would open a server-to-client event stream, which this server doesn't offer.
        response.status = 405;
        response.headers.emplace_back("Allow", std::string("POST, DELETE"));
        response.body = "Use POST.\n";
        response.connection_close = true;
        return;
    }

    //  Compare the media type only; ignore parameters like "; charset=utf-8".
    std::string media_type = to_lower(std::string(request.header("content-type")));
    size_t semicolon = media_type.find(';');
    if (semicolon != std::string::npos){
        media_type.erase(semicolon);
    }
    size_t type_begin = media_type.find_first_not_of(" \t");
    size_t type_end = media_type.find_last_not_of(" \t");
    media_type = type_begin == std::string::npos
        ? std::string() : media_type.substr(type_begin, type_end - type_begin + 1);
    if (!media_type.empty() && media_type != "application/json"){
        text_response(response, 415, "Content-Type must be application/json.\n");
        return;
    }

    //  A request with a session id must have a live session. Requests without
    //  one are served sessionless on purpose: strict servers reject them (the
    //  spec wants that for non-initialize requests), but staying lenient keeps
    //  simple clients and the tests working. A session id grants no access:
    //  the access checks above already ran.
    if (!session_id.empty()){
        std::lock_guard<Mutex> lg(m_lock);
        if (m_sessions.find(session_id) == m_sessions.end()){
            //  The spec's signal for "session expired; initialize again".
            json_response(response, 404, JsonRpc::error_response(
                JsonValue(), int(JsonRpcError::INVALID_REQUEST), "Session not found."
            ));
            return;
        }
    }

    JsonValue body = parse_json(request.body);
    if (body.is_null()){
        json_response(response, 400, JsonRpc::error_response(
            JsonValue(), int(JsonRpcError::PARSE_ERROR), "Parse error: the body is not valid JSON."
        ));
        return;
    }

    std::string new_session_id;
    std::string reply;
    bool has_reply = false;
    if (body.is_array()){
        //  JSON-RPC batch.
        const JsonArray& batch = body.to_array_throw();
        if (batch.empty()){
            json_response(response, 400, JsonRpc::error_response(
                JsonValue(), int(JsonRpcError::INVALID_REQUEST), "Empty batch."
            ));
            return;
        }
        //  "initialize" establishes a session, and one HTTP response can carry
        //  only one Mcp-Session-Id header, so a batch with several of them is
        //  ambiguous. (The spec's clients send initialize on its own anyway.)
        size_t initialize_count = 0;
        for (const JsonValue& message : batch){
            if (message.is_object()
                && message.to_object_throw().get_string_default("method") == "initialize"
            ){
                ++initialize_count;
            }
        }
        if (initialize_count > 1){
            json_response(response, 400, JsonRpc::error_response(
                JsonValue(), int(JsonRpcError::INVALID_REQUEST),
                "A batch may contain only one \"initialize\"."
            ));
            return;
        }

        std::string joined;
        for (const JsonValue& message : batch){
            std::string single = handle_message(message, session_id, context, new_session_id);
            if (!single.empty()){
                if (!joined.empty()){
                    joined += ",";
                }
                joined += single;
            }
        }
        if (!joined.empty()){
            has_reply = true;
            reply = "[" + joined + "]";
        }
    }else{
        reply = handle_message(body, session_id, context, new_session_id);
        has_reply = !reply.empty();
    }

    if (!has_reply){
        //  Only notifications/responses: nothing to return.
        response.status = 202;
        response.body.clear();
    }else{
        response.status = 200;
        response.headers.emplace_back("Content-Type", std::string("application/json"));
        response.body = std::move(reply);
    }
    if (!new_session_id.empty()){
        response.headers.emplace_back("Mcp-Session-Id", new_session_id);
    }
    //  Close the connection after each reply, so idle connections don't pile
    //  up between an agent's tool calls. Each holds two of the HTTP server's
    //  threads until it closes. The client opens a new connection for its
    //  next request.
    response.connection_close = true;
}


std::string McpServer::handle_message(
    const JsonValue& message,
    const std::string& session_id,
    const AbstractHttpServer::HandlerContext& connection,
    std::string& new_session_id
){
    JsonRpcRequest request;
    int code = 0;
    std::string error_message;
    if (!JsonRpc::parse_request(message, request, code, error_message)){
        //  A malformed message without an id gets null; with one, the id.
        JsonValue id = request.has_id ? request.id.clone() : JsonValue();
        return JsonRpc::error_response(id, code, error_message);
    }

    if (!request.has_id){
        //  Notification, e.g. notifications/initialized or notifications/cancelled.
        if (request.method == "notifications/cancelled"){
            handle_cancelled(request.params, session_id);
        }
        return "";
    }

    const JsonValue& id = request.id;
    const JsonValue& params = request.params;

    try{
        if (request.method == "initialize"){
            return JsonRpc::result_response(id, handle_initialize(params, new_session_id));
        }
        if (request.method == "ping"){
            return JsonRpc::result_response(id, JsonValue(JsonObject()));
        }
        if (request.method == "tools/list"){
            JsonObject result;
            result["tools"] = m_tools.tools_list();
            return JsonRpc::result_response(id, JsonValue(std::move(result)));
        }
        if (request.method == "tools/call"){
            std::string name;
            if (params.is_object()){
                const std::string* name_value = params.to_object_throw().get_string("name");
                if (name_value != nullptr){
                    name = *name_value;
                }
            }
            if (name.empty()){
                return JsonRpc::error_response(id, int(JsonRpcError::INVALID_PARAMS), "tools/call needs a \"name\".");
            }
            //  A shared pointer: the tool stays valid while its handler
            //  runs, even if another thread adds tools meanwhile.
            std::shared_ptr<const McpTool> tool = m_tools.find(name);
            if (tool == nullptr){
                return JsonRpc::error_response(id, int(JsonRpcError::INVALID_PARAMS), "Unknown tool: " + name);
            }
            //  Clients may leave out "arguments" for a tool that takes none.
            JsonValue arguments = JsonObject();
            if (params.is_object()){
                const JsonValue* args = params.to_object_throw().get_value("arguments");
                if (args != nullptr && !args->is_null()){
                    arguments = args->clone();
                }
            }
            std::string validation_error = ToolRegistry::validate_arguments(*tool, arguments);
            if (!validation_error.empty()){
                //  A tool error (not a protocol error), so the agent can read it and retry.
                return JsonRpc::result_response(id, to_json(
                    McpToolResult::error("Invalid arguments for " + tool->name + ": " + validation_error)
                ));
            }
            arguments = ToolRegistry::with_defaults(*tool, arguments);
            auto start = std::chrono::steady_clock::now();
            McpToolResult result;
            try{
                if (tool->handler != nullptr){
                    RunningCall call(*this, session_id, id, connection);
                    result = tool->handler(arguments, call);
                }else{
                    result = McpToolResult::error("The tool \"" + tool->name + "\" has no implementation.");
                }
            }catch (const std::exception& e){
                result = McpToolResult::error(e.what());
            }catch (const Exception& e){
                //  The project's exceptions don't derive from std::exception.
                result = McpToolResult::error(e.message());
            }
            auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start
            ).count();
            m_logger.log(
                tool->name + (result.is_error ? " failed" : " done") + " (" + std::to_string(millis) + " ms)",
                result.is_error ? COLOR_RED : COLOR_DARKGREEN
            );
            return JsonRpc::result_response(id, to_json(result));
        }
    }catch (const std::exception& e){
        m_logger.log("Error handling " + request.method + ": " + e.what(), COLOR_RED);
        return JsonRpc::error_response(id, int(JsonRpcError::INTERNAL_ERROR), std::string("Internal error: ") + e.what());
    }catch (const Exception& e){
        m_logger.log("Error handling " + request.method + ": " + e.message(), COLOR_RED);
        return JsonRpc::error_response(id, int(JsonRpcError::INTERNAL_ERROR), "Internal error: " + e.message());
    }

    //  Includes "server/discover" (protocol 2026-07-28): "method not found"
    //  tells newer clients to fall back to the initialize handshake.
    return JsonRpc::error_response(id, int(JsonRpcError::METHOD_NOT_FOUND), "Method not found: " + request.method);
}


void McpServer::handle_cancelled(const JsonValue& params, const std::string& session_id){
    //  Without a session, different clients can't be told apart, and they often use
    //  the same request ids. One could cancel the call of another.
    if (session_id.empty() || !params.is_object()){
        return;
    }
    const JsonValue* request_id = params.to_object_throw().get_value("requestId");
    if (request_id == nullptr){
        return;
    }
    std::lock_guard<Mutex> lg(m_lock);
    for (RunningCall* call : m_running_calls){
        if (call->is(session_id, *request_id)){
            call->cancel();
        }
    }
}


JsonValue McpServer::handle_initialize(const JsonValue& params, std::string& new_session_id){
    std::string requested;
    if (params.is_object()){
        requested = params.to_object_throw().get_string_default("protocolVersion");
    }
    const std::vector<std::string>& supported = supported_protocol_versions();
    std::string version = supported.front();
    for (const std::string& v : supported){
        if (v == requested){
            version = v;
            break;
        }
    }

    std::string client = "unknown client";
    if (params.is_object()){
        const JsonObject& params_obj = params.to_object_throw();
        const JsonObject* info = params_obj.get_object("clientInfo");
        if (info != nullptr){
            client = info->get_string_default("name", "unknown client") + " " + info->get_string_default("version");
        }
    }

    new_session_id = random_hex(16);
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_sessions[new_session_id] = ++m_session_counter;
        //  Clients that vanish never send DELETE; drop the oldest sessions.
        while (m_sessions.size() > MAX_SESSIONS){
            auto oldest = m_sessions.begin();
            for (auto iter = m_sessions.begin(); iter != m_sessions.end(); ++iter){
                if (iter->second < oldest->second){
                    oldest = iter;
                }
            }
            m_sessions.erase(oldest);
        }
    }
    m_logger.log("Agent connected: " + client + " (protocol " + version + ")", COLOR_BLUE);

    JsonObject capabilities;
    JsonObject tools_cap;
    tools_cap["listChanged"] = JsonValue(false);
    capabilities["tools"] = JsonValue(std::move(tools_cap));
    JsonObject server_info;
    server_info["name"] = JsonValue(m_config.server_name);
    server_info["version"] = JsonValue(m_config.server_version);
    JsonObject ret;
    ret["protocolVersion"] = JsonValue(version);
    ret["capabilities"] = JsonValue(std::move(capabilities));
    ret["serverInfo"] = JsonValue(std::move(server_info));
    if (!m_config.instructions.empty()){
        ret["instructions"] = JsonValue(m_config.instructions);
    }
    return JsonValue(std::move(ret));
}


}
}
