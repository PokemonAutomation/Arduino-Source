/*  MCP Server Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Loopback tests that run a real "HttpServer" with an "McpServer"
 *  handler on 127.0.0.1 and drive it with raw "ClientSocket" clients.
 *
 */

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <utility>
#include <vector>
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "Common/Cpp/HttpServer/HttpServer.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Sockets/ClientSocket.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "McpServer.h"
#include "McpServer_Tests.h"
#include "ToolRegistry.h"

namespace PokemonAutomation{

namespace{


using namespace Mcp;


struct Waiter{
    Mutex lock;
    ConditionVariable cv;

    bool wait_for(std::chrono::milliseconds timeout, const std::function<bool()>& pred){
        std::unique_lock<Mutex> lg(lock);
        return cv.wait_for(lg, timeout, pred);
    }

    void notify(){
        std::lock_guard<Mutex> lg(lock);
        cv.notify_all();
    }
};


//  Long enough that a moderately loaded machine can make it, short enough
//  that a real regression is still reported within the CI timeouts.
constexpr std::chrono::seconds MCP_TEST_WAIT{60};


std::string to_lower(std::string text){
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c){
        return (char)std::tolower(c);
    });
    return text;
}

std::string trim(const std::string& text){
    size_t begin = 0, end = text.size();
    while (begin < end && std::isspace((unsigned char)text[begin])){
        begin++;
    }
    while (end > begin && std::isspace((unsigned char)text[end - 1])){
        end--;
    }
    return text.substr(begin, end - begin);
}


struct RawResponse{
    int status = 0;
    std::map<std::string, std::string> headers;   //  lower-cased names
    std::string body;
};


//  A raw TCP client that accumulates everything it receives.
//  "received" is protected by "waiter.lock": the socket's receive thread
//  writes it, the test thread reads it.
struct TestMcpClient{
    Waiter waiter;
    std::string received;
    std::atomic<int> connected{0};
    std::atomic<int> disconnected{0};
    std::string connect_error;
    uint16_t port = 0;

    struct Listener : AbstractClientSocket::Listener{
        TestMcpClient* client;

        virtual void on_connect_finished(const std::string& error_message) override{
            {
                std::lock_guard<Mutex> lg(client->waiter.lock);
                client->connect_error = error_message;
            }
            client->connected++;
            client->waiter.notify();
        }

        virtual void on_receive_data(const void* data, size_t bytes) override{
            {
                std::lock_guard<Mutex> lg(client->waiter.lock);
                client->received.append((const char*)data, bytes);
            }
            client->waiter.notify();
        }

        virtual void on_disconnect(const std::string& error_message) override{
            client->disconnected++;
            client->waiter.notify();
        }
    } listener_impl;

    ClientSocket socket;

    explicit TestMcpClient(ThreadPool& thread_pool)
        : socket(thread_pool)
    {
        listener_impl.client = this;
        socket.add_listener(listener_impl);
    }

    //  Given the server's port, connect to it and return whether that worked.
    //  `request()` calls it again after the server closed the connection.
    bool connect(uint16_t server_port){
        port = server_port;
        const int connected_before = connected.load();
        socket.connect("127.0.0.1", port);
        const bool finished = waiter.wait_for(
            MCP_TEST_WAIT,
            [this, connected_before]{ return connected.load() > connected_before; }
        );
        if (!finished){
            return false;
        }
        std::lock_guard<Mutex> lg(waiter.lock);
        return connect_error.empty();
    }

    bool send_all(const std::string& bytes){
        size_t total = 0;
        while (total < bytes.size()){
            const size_t sent = socket.send(bytes.data() + total, bytes.size() - total);
            if (sent == 0){
                return false;
            }
            total += sent;
        }
        return true;
    }

    void clear_received(){
        std::lock_guard<Mutex> lg(waiter.lock);
        received.clear();
    }

    //  Sends one request and reads the response. Like a real HTTP client, it
    //  reconnects first if the server closed the previous connection, and it
    //  waits for that close after a "Connection: close" response, so the
    //  server is free for the next connection when this returns.
    bool request(
        const std::string& method,
        const std::string& path,
        const std::map<std::string, std::string>& headers,
        const std::string& body,
        RawResponse& out,
        std::string& error
    ){
        if (disconnected.load() >= connected.load() && !connect(port)){
            error = "The client did not reconnect";
            return false;
        }
        clear_received();
        std::string request = method + " " + path + " HTTP/1.1\r\n";
        for (const auto& [name, value] : headers){
            request += name + ": " + value + "\r\n";
        }
        request += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        if (!send_all(request)){
            error = "The client did not send the request";
            return false;
        }
        //  Phase 1: the response head. (The predicate runs with
        //  "waiter.lock" held, so it reads "received" directly.)
        const bool head_arrived = waiter.wait_for(
            MCP_TEST_WAIT,
            [this]{
                return received.find("\r\n\r\n") != std::string::npos;
            }
        );
        if (!head_arrived){
            error = "The server did not answer";
            return false;
        }
        //  Phase 2: the body.
        while (true){
            std::string data;
            size_t content_length = 0;
            {
                std::lock_guard<Mutex> lg(waiter.lock);
                data = received;
            }
            const size_t head_end = data.find("\r\n\r\n");
            const std::string head = data.substr(0, head_end);
            size_t line_begin = 0;
            out.status = 0;
            out.headers.clear();
            bool first_line = true;
            while (line_begin < head.size()){
                const size_t line_end = head.find('\n', line_begin);
                std::string line = head.substr(line_begin, line_end == std::string::npos
                    ? std::string::npos
                    : line_end - line_begin
                );
                if (!line.empty() && line.back() == '\r'){
                    line.pop_back();
                }
                if (first_line){
                    out.status = std::stoi(line.substr(8));
                    first_line = false;
                }else{
                    const size_t colon = line.find(':');
                    if (colon != std::string::npos){
                        out.headers[to_lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
                    }
                }
                if (line_end == std::string::npos){
                    break;
                }
                line_begin = line_end + 1;
            }
            const auto cl = out.headers.find("content-length");
            if (cl != out.headers.end()){
                content_length = std::stoul(cl->second);
            }
            const size_t needed = head_end + 4 + content_length;
            if (data.size() >= needed){
                out.body = data.substr(head_end + 4, content_length);
                const auto connection = out.headers.find("connection");
                if (connection != out.headers.end() && connection->second == "close"
                    && !waiter.wait_for(MCP_TEST_WAIT, [this]{
                        return disconnected.load() >= connected.load();
                    })
                ){
                    error = "The server did not close the connection after \"Connection: close\"";
                    return false;
                }
                return true;
            }
            if (!waiter.wait_for(MCP_TEST_WAIT, [this, needed]{
                return received.size() >= needed;
            })){
                error = "The response body did not arrive";
                return false;
            }
        }
    }
};


struct TestMcpServerListener : HttpServer::Listener{
    Waiter waiter;
    std::atomic<int> listen_finished{0};
    //  Protected by "waiter.lock" (written by the socket's thread).
    std::string last_listen_error;

    virtual void on_listen_finished(const std::string& error_message) override{
        {
            std::lock_guard<Mutex> lg(waiter.lock);
            last_listen_error = error_message;
        }
        listen_finished++;
        waiter.notify();
    }

    std::string last_listen_error_snapshot(){
        std::lock_guard<Mutex> lg(waiter.lock);
        return last_listen_error;
    }
};


class TestMcpServer : public UnitTest{
public:
    TestMcpServer(ThreadPool& thread_pool, std::string name)
        : UnitTest(std::move(name))
        , m_thread_pool(thread_pool)
    {
        m_threads = 2;
    }


protected:
    //  Starts "server" with "handler" on a free loopback port, waiting
    //  for the listen to finish.
    bool start_server(HttpServer& server, TestMcpServerListener& listener, HttpServer::Handler handler, uint16_t& port) const{
        for (int attempt = 0; attempt < 8; attempt++){
            uint16_t candidate;
            {
                std::lock_guard<Mutex> lg(m_rng_lock);
                candidate = (uint16_t)(40000 + m_rng() % 20000);
            }
            const int finished_before = listener.listen_finished.load();
            server.start("127.0.0.1", candidate, handler);
            if (!listener.waiter.wait_for(
                MCP_TEST_WAIT,
                [finished_before, &listener]{
                    return listener.listen_finished.load() > finished_before;
                }
            )){
                server.stop();
                continue;
            }
            if (listener.last_listen_error_snapshot().empty()){
                port = candidate;
                return true;
            }
            server.stop();
        }
        return false;
    }

protected:
    ThreadPool& m_thread_pool;
    mutable Mutex m_rng_lock;
    mutable std::mt19937 m_rng{std::random_device{}()};
};


//  Add two stub tools to "tools": "echo" takes {"text": ...} and returns
//  it; "boom" always fails, to exercise the is_error flag. A registry owns a
//  lock, so it can't be returned by value.
void add_test_tools(ToolRegistry& tools){
    JsonObject text_schema;
    text_schema["type"] = JsonValue(std::string("string"));
    JsonObject properties;
    properties["text"] = JsonValue(std::move(text_schema));
    JsonArray required;
    required.push_back(JsonValue(std::string("text")));
    JsonObject echo_schema;
    echo_schema["type"] = JsonValue(std::string("object"));
    echo_schema["properties"] = JsonValue(std::move(properties));
    echo_schema["required"] = JsonValue(std::move(required));
    tools.add_tool(
        "echo",
        "Echoes the given text back.",
        JsonValue(std::move(echo_schema)),
        [](const JsonValue& arguments) -> McpToolResult{
            return McpToolResult::text(arguments.to_object_throw().get_string_throw("text"));
        }
    );
    tools.add_tool(
        "boom",
        "Always fails, to test the is_error flag.",
        JsonValue(),
        [](const JsonValue&) -> McpToolResult{
            return McpToolResult::error("boom");
        }
    );
}


McpServerConfig make_test_config(bool with_token = false){
    McpServerConfig config;
    config.server_name = "Test MCP Server";
    config.server_version = "1.2.3";
    config.instructions = "You are talking to a test server.";
    if (with_token){
        config.access_token = "test-token-123";
    }
    return config;
}


//  A JSON-RPC request body with an integer id.
std::string rpc(int id, const std::string& method, const std::string& params = "{}"){
    return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id)
        + ",\"method\":\"" + method + "\",\"params\":" + params + "}";
}


struct NoOpLogger : Logger{
    virtual void log(const std::string& message, Color color = Color(), LogLevel level = LogLevel::Info) override{
        (void)message;
        (void)color;
        (void)level;
    }
};


}


namespace{


using namespace Mcp;


class Test_Mcp_Initialize : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                }, rpc(1, "initialize",
                    "{\"protocolVersion\":\"2025-06-18\","
                    "\"clientInfo\":{\"name\":\"Test Client\",\"version\":\"0.1\"}}"
                ), response, error)){
                    //  error already set
                }else{
                    if (response.status != 200){
                        error = "initialize was answered with " + std::to_string(response.status);
                    }else if (response.headers["connection"] != "close"){
                        error = "initialize was not answered with \"Connection: close\"";
                    }else{
                        const std::string& session = response.headers.count("mcp-session-id")
                            ? response.headers.at("mcp-session-id") : "";
                        if (session.empty()){
                            error = "initialize did not set Mcp-Session-Id";
                        }else{
                            JsonValue body = parse_json(response.body);
                            const JsonValue* result = body.is_object()
                                ? body.to_object_throw().get_value("result") : nullptr;
                            const JsonObject* result_obj = result != nullptr
                                ? result->to_object() : nullptr;
                            const JsonObject* server_info = result_obj != nullptr
                                ? result_obj->get_object("serverInfo") : nullptr;
                            if (result_obj == nullptr
                                || result_obj->get_string_default("protocolVersion") != "2025-06-18"
                                || server_info == nullptr
                                || server_info->get_string_default("name") != "Test MCP Server"
                                || server_info->get_string_default("version") != "1.2.3"
                            ){
                                error = "initialize did not answer with the negotiated version and server info:\n" + response.body;
                            }
                        }
                    }
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_ToolList : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    rpc(1, "tools/list"), response, error
                )){
                    //  error already set
                }else if (response.status != 200){
                    error = "tools/list was answered with " + std::to_string(response.status);
                }else{
                    JsonValue body = parse_json(response.body);
                    const JsonValue* result = body.is_object()
                        ? body.to_object_throw().get_value("result") : nullptr;
                    const JsonArray* tools_array = result != nullptr
                        ? result->to_object_throw().get_array("tools") : nullptr;
                    if (tools_array == nullptr || tools_array->size() != 2){
                        error = "tools/list did not list the two tools:\n" + response.body;
                    }else{
                        const JsonObject* first = tools_array->operator[](0).to_object();
                        const JsonObject* second = tools_array->operator[](1).to_object();
                        if (first == nullptr || second == nullptr
                            || first->get_string_default("name") != "echo"
                            || second->get_string_default("name") != "boom"
                        ){
                            error = "tools/list listed the wrong tools:\n" + response.body;
                        }
                    }
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_ToolCall : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        TestMcpClient client(m_thread_pool);
        if (!client.connect(port)){
            error = "The client did not connect";
        }else{
            //  A valid call.
            RawResponse response;
            if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                rpc(1, "tools/call", "{\"name\":\"echo\",\"arguments\":{\"text\":\"hello\"}}"),
                response, error
            )){
                //  error already set
            }else if (response.status != 200){
                error = "tools/call was answered with " + std::to_string(response.status);
            }else{
                JsonValue body = parse_json(response.body);
                const JsonValue* result = body.is_object()
                    ? body.to_object_throw().get_value("result") : nullptr;
                const JsonArray* content = result != nullptr
                    ? result->to_object_throw().get_array("content") : nullptr;
                const JsonValue* text = content != nullptr && content->size() == 1
                    ? content->operator[](0).to_object_throw().get_value("text") : nullptr;
                const bool is_error = result != nullptr
                    ? result->to_object_throw().get_boolean_default("isError") : true;
                if (text == nullptr || text->to_string_throw() != "hello" || is_error){
                    error = "tools/call did not echo the argument:\n" + response.body;
                }
            }

            if (error.empty()){
                //  A failing tool: is_error must be true.
                RawResponse failing_tool_response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    rpc(2, "tools/call", "{\"name\":\"boom\"}"), failing_tool_response, error
                )){
                    //  error already set
                }else if (failing_tool_response.status != 200){
                    error = "tools/call was answered with " + std::to_string(failing_tool_response.status);
                }else{
                    JsonValue body = parse_json(failing_tool_response.body);
                    const JsonValue* result = body.is_object()
                        ? body.to_object_throw().get_value("result") : nullptr;
                    const bool is_error = result != nullptr
                        ? result->to_object_throw().get_boolean_default("isError") : false;
                    if (!is_error){
                        error = "tools/call did not mark the failing tool as an error:\n" + failing_tool_response.body;
                    }
                }
            }

            if (error.empty()){
                //  A tool with missing required arguments: a tool error, not a crash.
                RawResponse missing_arguments_response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    rpc(3, "tools/call", "{\"name\":\"echo\"}"), missing_arguments_response, error
                )){
                    //  error already set
                }else{
                    JsonValue body = parse_json(missing_arguments_response.body);
                    const JsonValue* result = body.is_object()
                        ? body.to_object_throw().get_value("result") : nullptr;
                    const JsonValue* content = result != nullptr
                        ? result->to_object_throw().get_value("content") : nullptr;
                    const bool is_error = result != nullptr
                        ? result->to_object_throw().get_boolean_default("isError") : false;
                    if (!is_error || content == nullptr
                        || missing_arguments_response.body.find("Invalid arguments") == std::string::npos
                    ){
                        error = "tools/call did not report the invalid arguments:\n" + missing_arguments_response.body;
                    }
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_UnknownToolAndMethod : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    rpc(1, "tools/call", "{\"name\":\"nope\"}"), response, error
                )){
                    //  error already set
                }else if (response.body.find("-32602") == std::string::npos
                    || response.body.find("Unknown tool") == std::string::npos
                ){
                    error = "The unknown tool was not reported:\n" + response.body;
                }
                if (error.empty()){
                    if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                        rpc(2, "no/such/method"), response, error
                    )){
                        //  error already set
                    }else if (response.body.find("-32601") == std::string::npos){
                        error = "The unknown method was not reported:\n" + response.body;
                    }
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_AccessToken : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config(/*with_token=*/true));
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        const std::string body = rpc(1, "ping");
        {
            //  No token.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    body, response, error
                )){
                    //  error already set
                }else if (response.status != 401){
                    error = "A request without a token was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  Wrong token.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                    {"Authorization", "Bearer wrong-token"},
                }, body, response, error
                )){
                    //  error already set
                }else if (response.status != 401){
                    error = "A request with a wrong token was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  Right token.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                    {"Authorization", "Bearer test-token-123"},
                }, body, response, error
                )){
                    //  error already set
                }else if (response.status != 200){
                    error = "A request with the right token was answered with " + std::to_string(response.status);
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_OriginAndHost : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        const std::string body = rpc(1, "ping");
        {
            //  A web page's origin.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                    {"Origin", "https://evil.example.com"},
                }, body, response, error
                )){
                    //  error already set
                }else if (response.status != 403){
                    error = "A web origin was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  A foreign Host (DNS rebinding).
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                    {"Host", "evil.example.com"},
                }, body, response, error
                )){
                    //  error already set
                }else if (response.status != 403){
                    error = "A foreign host was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  A local origin is fine.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                    {"Origin", "http://localhost:1234"},
                }, body, response, error
                )){
                    //  error already set
                }else if (response.status != 200){
                    error = "A local origin was answered with " + std::to_string(response.status);
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_SessionLifecycle : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        std::string session;
        {
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    rpc(1, "initialize"), response, error
                )){
                    //  error already set
                }else{
                    session = response.headers.count("mcp-session-id")
                        ? response.headers.at("mcp-session-id") : "";
                    if (session.empty()){
                        error = "initialize did not set Mcp-Session-Id";
                    }else{
                        //  DELETE the session.
                        if (!client.request("DELETE", "/mcp", {{"Mcp-Session-Id", session}},
                            "", response, error
                        )){
                            //  error already set
                        }else if (response.status != 200){
                            error = "DELETE was answered with " + std::to_string(response.status);
                        }
                    }
                }
            }
        }
        if (error.empty()){
            //  The session is gone.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "application/json"},
                    {"Mcp-Session-Id", session},
                }, rpc(2, "ping"), response, error
                )){
                    //  error already set
                }else if (response.status != 404){
                    error = "A dead session was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  DELETE again: session not found.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("DELETE", "/mcp", {{"Mcp-Session-Id", session}},
                    "", response, error
                )){
                    //  error already set
                }else if (response.status != 404){
                    error = "DELETE of a dead session was answered with " + std::to_string(response.status);
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_Notification : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", response, error
                )){
                    //  error already set
                }else if (response.status != 202 || !response.body.empty()){
                    error = "A notification was answered with " + std::to_string(response.status);
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_AbandonedCall : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        //  A tool that runs until its client no longer waits for it.
        std::atomic<int> started{0};
        std::atomic<int> ended{0};
        Waiter tool_waiter;
        tools.add_tool(
            "wait", "Runs until the client gives up.", JsonValue(),
            [&](const JsonValue&, const ToolCallContext& context) -> McpToolResult{
                started++;
                tool_waiter.notify();
                const auto deadline = std::chrono::steady_clock::now() + MCP_TEST_WAIT;
                while (context.client_is_waiting() && std::chrono::steady_clock::now() < deadline){
                    tool_waiter.wait_for(std::chrono::milliseconds(5), []{ return false; });
                }
                if (!context.client_is_waiting()){
                    ended++;
                }
                tool_waiter.notify();
                return McpToolResult::text("ended");
            }
        );
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error = run_client(port, started, ended, tool_waiter);
        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }

private:
    //  Return a new session's id, or an empty string on failure.
    std::string open_session(uint16_t port) const{
        TestMcpClient client(m_thread_pool);
        RawResponse response;
        std::string error;
        if (!client.connect(port) || !client.request(
            "POST", "/mcp", {{"Content-Type", "application/json"}}, rpc(1, "initialize"), response, error
        )){
            return "";
        }
        const auto session = response.headers.find("mcp-session-id");
        return session == response.headers.end() ? "" : session->second;
    }

    //  Send a "notifications/cancelled" for request "request_id". Leave out the
    //  session header if "session" is empty. Return an error, or an empty string.
    std::string cancel(uint16_t port, const std::string& session, const std::string& request_id) const{
        TestMcpClient client(m_thread_pool);
        if (!client.connect(port)){
            return "The cancelling client did not connect";
        }
        std::map<std::string, std::string> headers{{"Content-Type", "application/json"}};
        if (!session.empty()){
            headers["Mcp-Session-Id"] = session;
        }
        RawResponse response;
        std::string error;
        if (client.request("POST", "/mcp", headers,
            "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":" + request_id + "}}",
            response, error
        ) && response.status != 202){
            error = "A cancel was answered with " + std::to_string(response.status);
        }
        return error;
    }

    //  Call the "wait" tool with request id "id", and don't wait for the answer.
    bool start_call(TestMcpClient& client, uint16_t port, const std::string& session, int id) const{
        const std::string body = rpc(id, "tools/call", "{\"name\":\"wait\"}");
        return client.connect(port) && client.send_all(
            "POST /mcp HTTP/1.1\r\nContent-Type: application/json\r\nMcp-Session-Id: " + session
            + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body
        );
    }

    std::string run_client(
        uint16_t port, const std::atomic<int>& started, const std::atomic<int>& ended, Waiter& tool_waiter
    ) const{
        const std::string session = open_session(port);
        const std::string other_session = open_session(port);
        if (session.empty() || other_session.empty()){
            return "initialize did not set Mcp-Session-Id";
        }

        TestMcpClient client(m_thread_pool);
        if (!start_call(client, port, session, 7)
            || !tool_waiter.wait_for(MCP_TEST_WAIT, [&]{ return started.load() == 1; })
        ){
            return "The first call did not start";
        }
        //  None of these name this call: another id, the same id as a string, another
        //  session, and no session.
        for (const auto& [cancel_session, request_id] : std::vector<std::pair<std::string, std::string>>{
            {session, "8"}, {session, "\"7\""}, {other_session, "7"}, {"", "7"},
        }){
            const std::string error = cancel(port, cancel_session, request_id);
            if (!error.empty()){
                return error;
            }
        }
        if (tool_waiter.wait_for(std::chrono::milliseconds(100), [&]{ return ended.load() != 0; })){
            return "A cancel for another call ended this call";
        }
        const std::string error = cancel(port, session, "7");
        if (!error.empty()){
            return error;
        }
        if (!tool_waiter.wait_for(MCP_TEST_WAIT, [&]{ return ended.load() == 1; })){
            return "The cancel did not end the call";
        }

        {
            TestMcpClient leaving_client(m_thread_pool);
            if (!start_call(leaving_client, port, session, 9)
                || !tool_waiter.wait_for(MCP_TEST_WAIT, [&]{ return started.load() == 2; })
            ){
                return "The second call did not start";
            }
            //  The client disconnects here.
        }
        if (!tool_waiter.wait_for(MCP_TEST_WAIT, [&]{ return ended.load() == 2; })){
            return "The call did not end after its client disconnected";
        }
        return "";
    }
};


class Test_Mcp_Batch : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    "[" + rpc(1, "ping") + "," + rpc(2, "ping") + "]", response, error
                )){
                    //  error already set
                }else if (response.status != 200){
                    error = "The batch was answered with " + std::to_string(response.status);
                }else{
                    JsonValue body_json = parse_json(response.body);
                    const JsonArray* replies = body_json.is_array() ? body_json.to_array() : nullptr;
                    bool ok = replies != nullptr && replies->size() == 2;
                    if (ok){
                        int64_t id1 = 0, id2 = 0;
                        ok = replies->operator[](0).to_object_throw().read_integer(id1, "id");
                        ok = ok && replies->operator[](1).to_object_throw().read_integer(id2, "id");
                        ok = ok && (id1 == 1 || id1 == 2) && (id1 != id2);
                    }
                    if (!ok){
                        error = "The batch was not answered with an array of two responses:\n" + response.body;
                    }
                }

                //  Two initializes in one batch are ambiguous: one HTTP response
                //  can carry only one Mcp-Session-Id header. The server closed
                //  the connection after the response above, so the client
                //  reconnects for this one.
                if (error.empty()){
                    if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                        "[" + rpc(1, "initialize") + "," + rpc(2, "initialize") + "]", response, error
                    )){
                        //  error already set
                    }else if (response.status != 400){
                        error = "A batch with two initializations was answered with " + std::to_string(response.status);
                    }
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


class Test_Mcp_Malformed : public TestMcpServer{
public:
    using TestMcpServer::TestMcpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        NoOpLogger nop;
        ToolRegistry tools;
        add_test_tools(tools);
        McpServer mcp(nop, tools, make_test_config());
        HttpServer server(m_thread_pool);
        TestMcpServerListener listener;
        server.add_listener(listener);
        uint16_t port;
        if (!start_server(server, listener, [&mcp](
            const AbstractHttpServer::Request& request,
            AbstractHttpServer::Response& response,
            AbstractHttpServer::HandlerContext& context
        ){
            mcp.handle(request, response, context);
        }, port)){
            return "Failed to start the server";
        }

        std::string error;
        const std::string body = rpc(1, "ping");
        {
            //  Not JSON.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {{"Content-Type", "application/json"}},
                    "not json", response, error
                )){
                    //  error already set
                }else if (response.status != 400
                    || response.body.find("-32700") == std::string::npos
                ){
                    error = "A malformed body was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  GET: no event stream is offered.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("GET", "/mcp", {}, "", response, error
                )){
                    //  error already set
                }else if (response.status != 405){
                    error = "GET was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  Wrong content type.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/mcp", {
                    {"Content-Type", "text/plain"},
                }, body, response, error
                )){
                    //  error already set
                }else if (response.status != 415){
                    error = "A text/plain body was answered with " + std::to_string(response.status);
                }
            }
        }
        if (error.empty()){
            //  Wrong path.
            TestMcpClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                RawResponse response;
                if (!client.request("POST", "/nope", {{"Content-Type", "application/json"}},
                    body, response, error
                )){
                    //  error already set
                }else if (response.status != 404){
                    error = "The wrong path was answered with " + std::to_string(response.status);
                }
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


}


void add_tests_McpServer(UnitTestDatabase& database, ThreadPool& thread_pool){
    database.add<Test_Mcp_Initialize>(
        thread_pool, "McpServer - initialize handshake and ping"
    );
    database.add<Test_Mcp_ToolList>(
        thread_pool, "McpServer - tools/list lists the registered tools"
    );
    database.add<Test_Mcp_ToolCall>(
        thread_pool, "McpServer - tools/call runs the tool and reports errors"
    );
    database.add<Test_Mcp_UnknownToolAndMethod>(
        thread_pool, "McpServer - unknown tools and methods are reported"
    );
    database.add<Test_Mcp_AccessToken>(
        thread_pool, "McpServer - the Bearer token is enforced"
    );
    database.add<Test_Mcp_OriginAndHost>(
        thread_pool, "McpServer - web origins and foreign hosts are rejected"
    );
    database.add<Test_Mcp_SessionLifecycle>(
        thread_pool, "McpServer - sessions end with DELETE"
    );
    database.add<Test_Mcp_Notification>(
        thread_pool, "McpServer - notifications get a 202"
    );
    database.add<Test_Mcp_AbandonedCall>(
        thread_pool, "McpServer - a call ends when its client cancels it or disconnects"
    );
    database.add<Test_Mcp_Batch>(
        thread_pool, "McpServer - batches are answered as arrays"
    );
    database.add<Test_Mcp_Malformed>(
        thread_pool, "McpServer - malformed requests and methods are rejected"
    );
}


}
