/*  HTTP Server Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Loopback tests that run a real "HttpServer" (the platform's default
 *  server socket backend) on 127.0.0.1 and drive it with raw
 *  "ClientSocket" clients.
 *
 */

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "Common/Cpp/HttpServer/HttpServer.h"
#include "Common/Cpp/Sockets/ClientSocket.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "HttpServer_Tests.h"

namespace PokemonAutomation{

namespace{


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
constexpr std::chrono::seconds HTTP_TEST_WAIT{60};


//  A handler gate: handlers notify "started" when they begin, and block on
//  "wait_for_release()" until the test releases them.
struct HandlerGate{
    Waiter started;

    Mutex lock;
    ConditionVariable cv;
    std::atomic<bool> released{false};

    void wait_for_release(std::chrono::milliseconds timeout){
        std::unique_lock<Mutex> lg(lock);
        cv.wait_for(lg, timeout, [this]{
            return released.load(std::memory_order_relaxed);
        });
    }

    void release(){
        released.store(true, std::memory_order_release);
        std::lock_guard<Mutex> lg(lock);
        cv.notify_all();
    }
};


//  A raw TCP client that accumulates everything it receives.
//  "received" and the error strings are protected by "waiter.lock": the
//  socket's receive thread writes them, the test thread reads them.
struct TestClient{
    Waiter waiter;
    std::string received;
    std::atomic<int> connected{0};
    std::atomic<int> disconnected{0};
    std::string connect_error;
    std::string disconnect_error;

    struct Listener : AbstractClientSocket::Listener{
        TestClient* client;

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
            {
                std::lock_guard<Mutex> lg(client->waiter.lock);
                client->disconnect_error = error_message;
            }
            client->disconnected++;
            client->waiter.notify();
        }
    } listener_impl;

    ClientSocket socket;

    explicit TestClient(ThreadPool& thread_pool)
        : socket(thread_pool)
    {
        listener_impl.client = this;
        socket.add_listener(listener_impl);
    }

    bool connect(uint16_t port){
        socket.connect("127.0.0.1", port);
        const bool finished = waiter.wait_for(
            HTTP_TEST_WAIT,
            [this]{ return connected.load() >= 1; }
        );
        //  "on_connect_finished" fires for a failed connect too (with
        //  the error message): report the failure here instead of
        //  letting the test fail later with an opaque "did not send
        //  the request" on the dead socket.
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

    bool wait_for_bytes(size_t n){
        //  The predicate runs with "waiter.lock" held, so it may read
        //  "received" directly.
        return waiter.wait_for(
            HTTP_TEST_WAIT,
            [this, n]{ return received.size() >= n; }
        );
    }

    //  A consistent copy of everything received so far, for assertions.
    std::string received_snapshot(){
        std::lock_guard<Mutex> lg(waiter.lock);
        return received;
    }
};


struct TestServerListener : HttpServer::Listener{
    Waiter waiter;
    std::atomic<int> listen_finished{0};
    //  Protected by "waiter.lock" (written by the socket's thread).
    std::string last_listen_error;
    std::atomic<int> connected{0};
    std::atomic<int> disconnected{0};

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

    virtual void on_connect() override{
        connected++;
        waiter.notify();
    }

    virtual void on_disconnect(const std::string& error_message) override{
        disconnected++;
        waiter.notify();
    }
};


class TestHttpServer : public UnitTest{
public:
    TestHttpServer(ThreadPool& thread_pool, std::string name)
        : UnitTest(std::move(name))
        , m_thread_pool(thread_pool)
    {
        m_threads = 2;
    }


protected:
    //  Starts the server with "handler" on a free loopback port, waiting
    //  for the listen to finish. "handler" is copied on each attempt.
    bool start_server(HttpServer& server, TestServerListener& listener, HttpServer::Handler handler, uint16_t& port) const{
        for (int attempt = 0; attempt < 8; attempt++){
            uint16_t candidate;
            {
                std::lock_guard<Mutex> lg(m_rng_lock);
                candidate = (uint16_t)(40000 + m_rng() % 20000);
            }
            const int finished_before = listener.listen_finished.load();
            server.start("127.0.0.1", candidate, handler);
            if (!listener.waiter.wait_for(
                HTTP_TEST_WAIT,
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
            //  A failed listen leaves the server "started but not
            //  listening"; stop() cleans that up before the next attempt.
            server.stop();
        }
        return false;
    }

protected:
    ThreadPool& m_thread_pool;

private:
    mutable Mutex m_rng_lock;
    mutable std::mt19937 m_rng{std::random_device{}()};
};


//  A POST request is parsed (method, path, query, headers, body) and the
//  response carries the extra headers and the exact body; the connection
//  stays keep-alive.
class Test_Http2_PostEcho : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request& request, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.headers.push_back({"X-Test", "yes"});
            response.body = request.path + "|" + request.query + "|" + request.header("X-Client") + "|" + request.body;
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!server_listener.waiter.wait_for(
                HTTP_TEST_WAIT,
                [&server_listener]{ return server_listener.connected.load() >= 1; }
            )){
                error = "The server did not call on_connect";
            }else if (!client.send_all(
                "POST /mcp?session=abc HTTP/1.1\r\n"
                "Host: 127.0.0.1\r\n"
                "X-Client: unit-test\r\n"
                "Content-Length: 5\r\n"
                "\r\n"
                "hello"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "X-Test: yes\r\n"
                    "Content-Length: 32\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "/mcp|session=abc|unit-test|hello";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive the full response";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
                }
            }
            //  The client goes out of scope here and closes the socket.
        }

        if (error.empty() &&
            !server_listener.waiter.wait_for(
                HTTP_TEST_WAIT,
                [&server_listener]{ return server_listener.disconnected.load() >= 1; }
            )
        ){
            error = "The server did not call on_disconnect";
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  Two requests sent back to back on one connection (the second is already
//  buffered while the first is being answered): both must be answered, in
//  order.
class Test_Http2_PipelinedKeepAlive : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request& request, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.body = "r" + request.body;
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST /a HTTP/1.1\r\n"
                "Content-Length: 3\r\n"
                "\r\n"
                "one"
                "POST /b HTTP/1.1\r\n"
                "Content-Length: 3\r\n"
                "\r\n"
                "two"
            )){
                error = "The client did not send the requests";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "rone"
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "rtwo";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive both responses (got " + std::to_string(client.received_snapshot().size()) + " of " + std::to_string(expected.size()) + " bytes)";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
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


//  "Connection: close" in the request: the response says so, the server
//  closes the connection, and it keeps serving new clients.
class Test_Http2_ConnectionClose : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.body = "done";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "Connection: close\r\n"
                "\r\n"
                "x"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "done";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive the full response";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
                }else if (!client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client]{ return client.disconnected.load() >= 1; }
                )){
                    error = "The server did not close the connection";
                }
            }
        }

        if (error.empty()){
            //  The server must keep listening for a new client.
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not reconnect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "y"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "done";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "The reconnected client did not get a good response:\n" + client.received_snapshot();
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


//  A request line that is not "METHOD SP TARGET SP VERSION" gets a 400 and
//  a closed connection; the server recovers and serves a new client.
class Test_Http2_BadRequest : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.body = "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all("GARBAGE\r\n\r\n")){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 400 Bad Request\r\n"
                    "Content-Length: 19\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "Malformed request.\n";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "Bad error response:\n" + client.received_snapshot();
                }
            }
        }

        if (error.empty()){
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not reconnect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 0\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 2\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "ok";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "The server did not recover:\n" + client.received_snapshot();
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


//  Chunked request bodies are not supported: 501 and a closed connection,
//  and the handler is never called.
class Test_Http2_ChunkedRejected : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        std::atomic<bool> handler_called{false};
        auto handler = [&handler_called](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            handler_called = true;
            response.status = 200;
            response.body = "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Transfer-Encoding: chunked\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 501 Not Implemented\r\n"
                    "Content-Length: 44\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "Chunked transfer encoding is not supported.\n";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "Bad error response:\n" + client.received_snapshot();
                }
            }
        }

        if (error.empty() && handler_called.load()){
            error = "The handler was called for a rejected request";
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  A content-length above the body limit is rejected with 413 before the
//  (never sent) body arrives, and the handler is never called.
class Test_Http2_BodyTooLarge : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        std::atomic<bool> handler_called{false};
        auto handler = [&handler_called](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            handler_called = true;
            response.status = 200;
            response.body = "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 2097152\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 413 Payload Too Large\r\n"
                    "Content-Length: 24\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "Request body too large.\n";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "Bad error response:\n" + client.received_snapshot();
                }
            }
        }

        if (error.empty() && handler_called.load()){
            error = "The handler was called for a rejected request";
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  A complete header section over the size limit is rejected with 400,
//  even though it arrives in one piece (the in-progress limit check only
//  fires while the terminator is still missing).
class Test_Http2_HeadersTooLarge : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        std::atomic<bool> handler_called{false};
        auto handler = [&handler_called](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            handler_called = true;
            response.status = 200;
            response.body = "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        //  50 headers of about 1.5 KiB each: about 75 KiB of headers -
        //  under the 100-header count limit, over the 64 KiB size limit.
        std::string request = "POST / HTTP/1.1\r\n";
        for (int i = 0; i < 50; i++){
            request += "X-Filler-";
            request += std::to_string(i);
            request += ": ";
            request += std::string(1490, 'a');
            request += "\r\n";
        }
        request += "\r\n";

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(request)){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 400 Bad Request\r\n"
                    "Content-Length: 19\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "Malformed request.\n";
                //  The server rejects the request while the client is
                //  still streaming it, and closes with the rest of the
                //  request unread: on Windows that resets the connection
                //  instead of closing it cleanly, and the reset makes the
                //  peer discard the response written just before the
                //  close (#1965/#1966's close contract: promptness and
                //  integrity of delivered data, not delivery of pre-close
                //  data - which no platform can guarantee). Wait for
                //  either the response or the disconnect, and accept a
                //  rejection that arrives as a reset with nothing (or a
                //  prefix) delivered, as long as it is not a wrong
                //  response.
                const bool finished = client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client, &expected]{
                        return client.received.size() >= expected.size()
                            || client.disconnected.load(std::memory_order_relaxed) >= 1;
                    }
                );
                const std::string received = client.received_snapshot();
                if (!finished){
                    error = "The server neither responded nor closed the connection";
                }else if (received == expected){
                    //  The full response made it: the normal path.
                }else if (received.empty() || expected.compare(0, received.size(), received) == 0){
                    //  The connection was reset before (or partway
                    //  through) the response was delivered. "finished"
                    //  only ends on a disconnect or the full response,
                    //  and a partial receipt implies a disconnect, so
                    //  this is the reset path: an acceptable rejection.
                }else{
                    error = "Bad error response:\n" + received;
                }
            }
        }

        if (error.empty() && handler_called.load()){
            error = "The handler was called for a rejected request";
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  A connection that sends more data than the receive buffer cap (about
//  2 MiB) is closed without a response, and the server keeps listening.
class Test_Http2_BufferCap : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        std::atomic<int> handler_calls{0};
        auto handler = [&handler_calls](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            handler_calls++;
            response.status = 200;
            response.body = "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else{
                //  A never-completing request far larger than the buffer
                //  cap: the server closes the connection without a
                //  response. (The send may fail partway through once the
                //  server has hung up; that is expected.)
                const std::string flood(3u << 20, 'A');
                client.send_all(flood);
                if (!client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client]{ return client.disconnected.load() >= 1; }
                )){
                    error = "The server did not close the over-cap connection";
                }
            }
        }

        if (error.empty() && handler_calls.load() != 0){
            error = "The handler was called for a capped connection";
        }

        if (error.empty()){
            //  The server must still be listening afterwards.
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect after the cap test";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 0\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 2\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "ok";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "The server did not answer after the cap test:\n" + client.received_snapshot();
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


//  "Expect: 100-continue" is answered with "100 Continue" as soon as the
//  headers are validated - before the body arrives, which is what a
//  client waiting for the interim response is waiting for - and the
//  final response carries the body.
class Test_Http2_ExpectContinue : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request& request, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.body = request.body;
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 5\r\n"
                "Expect: 100-continue\r\n"
                "\r\n"
            )){
                error = "The client did not send the headers";
            }else{
                const std::string continue_response = "HTTP/1.1 100 Continue\r\n\r\n";
                if (!client.wait_for_bytes(continue_response.size())
                    || client.received_snapshot().compare(0, continue_response.size(), continue_response) != 0
                ){
                    error = "The server did not answer the interim response:\n" + client.received_snapshot();
                }else if (!client.send_all("hello")){
                    error = "The client did not send the body";
                }else{
                    const std::string expected =
                        "HTTP/1.1 100 Continue\r\n\r\n"
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Length: 5\r\n"
                        "Connection: keep-alive\r\n"
                        "\r\n"
                        "hello";
                    if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                        error = "Bad response:\n" + client.received_snapshot();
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


//  The client disconnects while the handler is still running: the handler
//  sees it via "HandlerContext::connection_alive()", its response is
//  discarded, and the server keeps serving new clients.
class Test_Http2_DisconnectDuringHandler : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        HandlerGate gate;
        std::atomic<int> call_count{0};
        std::atomic<bool> first_call_alive{false};
        std::atomic<bool> first_call_saw_disconnect{false};

        auto handler = [&gate, &call_count, &first_call_alive, &first_call_saw_disconnect](
            const HttpServer::Request&,
            HttpServer::Response& response,
            HttpServer::HandlerContext& context
        ){
            const int call = call_count.fetch_add(1) + 1;
            if (call == 1){
                first_call_alive = context.connection_alive();
                gate.started.notify();
                gate.wait_for_release(HTTP_TEST_WAIT);
                first_call_saw_disconnect = !context.connection_alive();
            }
            response.status = 200;
            response.body = "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "x"
            )){
                error = "The client did not send the request";
            }else if (!gate.started.wait_for(
                HTTP_TEST_WAIT,
                [&first_call_alive]{ return first_call_alive.load(); }
            )){
                error = "The handler did not start";
            }
            //  The client goes out of scope here and closes the socket,
            //  while the handler is still blocked on the gate.
        }

        if (error.empty() &&
            !server_listener.waiter.wait_for(
                HTTP_TEST_WAIT,
                [&server_listener]{ return server_listener.disconnected.load() >= 1; }
            )
        ){
            error = "The server did not call on_disconnect";
        }

        if (error.empty()){
            gate.release();
        }

        if (error.empty()){
            //  The server must keep serving new clients.
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not reconnect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "y"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 2\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "ok";
                if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                    error = "The server did not recover:\n" + client.received_snapshot();
                }
            }
        }

        if (error.empty()){
            //  Wait for the first handler to have recorded its observation.
            if (!gate.started.wait_for(
                HTTP_TEST_WAIT,
                [&first_call_saw_disconnect, &call_count]{
                    return call_count.load() >= 1 && first_call_saw_disconnect.load();
                }
            )){
                error = "The handler did not record the disconnect";
            }
        }

        if (error.empty()){
            if (!first_call_alive.load()){
                error = "The handler did not see the connection as alive on entry";
            }else if (!first_call_saw_disconnect.load()){
                error = "The handler did not see the disconnect via connection_alive()";
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  The client disconnects while the handler is still running, and a new
//  client connects before the handler returns: the old task must discard
//  its response instead of writing it into the new client's socket.
class Test_Http2_ReconnectWhileHandlerRunning : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        HandlerGate gate;
        std::atomic<bool> first_call_alive{false};

        auto handler = [&gate, &first_call_alive](
            const HttpServer::Request& request,
            HttpServer::Response& response,
            HttpServer::HandlerContext& context
        ){
            if (request.path == "/a"){
                first_call_alive = context.connection_alive();
                gate.started.notify();
                gate.wait_for_release(HTTP_TEST_WAIT);
            }
            response.status = 200;
            response.body = (request.path == "/a") ? "A" : "ok";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        TestClient client_a(m_thread_pool);
        TestClient client_b(m_thread_pool);
        {
            if (!client_a.connect(port)){
                error = "The first client did not connect";
            }else if (!client_a.send_all(
                "POST /a HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "x"
            )){
                error = "The first client did not send the request";
            }else if (!gate.started.wait_for(
                HTTP_TEST_WAIT,
                [&first_call_alive]{ return first_call_alive.load(); }
            )){
                error = "The handler did not start";
            }
        }

        if (error.empty()){
            //  Disconnect the first client (closing its socket while it is
            //  still in scope, so its connection task keeps running) and
            //  wait for the server to report the disconnect.
            client_a.socket.close();
            if (!server_listener.waiter.wait_for(
                HTTP_TEST_WAIT,
                [&server_listener]{ return server_listener.disconnected.load() >= 1; }
            )){
                error = "The server did not report the first client's disconnect";
            }
        }

        if (error.empty()){
            //  Connect the second client while the first connection's
            //  handler is still blocked on the gate. Waiting for the
            //  second on_connect guarantees the second connection is
            //  being served by the time the gate is released.
            if (!client_b.connect(port)){
                error = "The second client did not connect";
            }else if (!server_listener.waiter.wait_for(
                HTTP_TEST_WAIT,
                [&server_listener]{ return server_listener.connected.load() >= 2; }
            )){
                error = "The server did not accept the second client";
            }
        }

        if (error.empty()){
            gate.release();
        }

        if (error.empty()){
            //  The second client's first bytes must be its own response:
            //  the first client's late response was discarded, not
            //  written into this socket.
            if (!client_b.send_all(
                "POST /b HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "y"
            )){
                error = "The second client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 2\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "ok";
                if (!client_b.wait_for_bytes(expected.size()) || client_b.received_snapshot() != expected){
                    error = "The second client received a stray response:\n" + client_b.received_snapshot();
                }
            }
        }

        if (error.empty() && !first_call_alive.load()){
            error = "The handler did not see the connection as alive on entry";
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  "stop()" while the handler is still running blocks until the handler
//  returns, and "start()" works afterwards.
class Test_Http2_StopDuringHandler : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        HandlerGate gate;
        std::atomic<bool> handler_started{false};
        std::atomic<bool> saw_disconnect_on_stop{false};

        auto handler = [&gate, &handler_started, &saw_disconnect_on_stop](
            const HttpServer::Request&,
            HttpServer::Response& response,
            HttpServer::HandlerContext& context
        ){
            handler_started = true;
            gate.started.notify();
            gate.wait_for_release(HTTP_TEST_WAIT);
            //  Then stay alive while the connection is alive: the pattern
            //  a long-running tool call uses. stop() marks the connection
            //  dead before it waits for this handler, so the loop must
            //  terminate - without that mark this would spin forever and
            //  stop() would hang.
            while (context.connection_alive()){
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            saw_disconnect_on_stop = !context.connection_alive();
            response.status = 200;
            response.body = "late";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "POST / HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "x"
            )){
                error = "The client did not send the request";
            }else if (!gate.started.wait_for(
                HTTP_TEST_WAIT,
                [&handler_started]{ return handler_started.load(); }
            )){
                error = "The handler did not start";
            }
        }

        if (error.empty()){
            //  stop() blocks until the in-flight handler returns. Release
            //  the handler from a pool thread so this thread can call it.
            //  The handle is kept (dispatch is [[nodiscard]]); its
            //  destructor waits for the trivial release task to finish.
            AsyncTask releaser_task = m_thread_pool.dispatch([&gate]{
                gate.release();
            });
            server.stop();
            if (server.is_running()){
                error = "The server is still running after stop()";
            }
        }

        if (error.empty() && !saw_disconnect_on_stop.load()){
            error = "The handler did not see the connection as gone after stop()";
        }

        if (error.empty()){
            //  Start again (on a fresh port) and serve a fresh request.
            auto simple_handler = [](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
                response.status = 200;
                response.body = "ok";
            };
            if (!start_server(server, server_listener, simple_handler, port)){
                error = "Failed to restart the server";
            }else{
                TestClient client(m_thread_pool);
                if (!client.connect(port)){
                    error = "The client did not connect to the restarted server";
                }else if (!client.send_all(
                    "POST / HTTP/1.1\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"
                )){
                    error = "The client did not send the request";
                }else{
                    const std::string expected =
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Length: 2\r\n"
                        "Connection: keep-alive\r\n"
                        "\r\n"
                        "ok";
                    if (!client.wait_for_bytes(expected.size()) || client.received_snapshot() != expected){
                        error = "The restarted server did not answer:\n" + client.received_snapshot();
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


//  The server serves two clients at once: while the first client's
//  handler is blocked, a second client connects and gets its own
//  response. Once the handler is released, the first client gets its
//  response too.
class Test_Http2_TwoClientsAtOnce : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        HandlerGate gate;
        std::atomic<bool> slow_started{false};
        auto handler = [&gate, &slow_started](
            const HttpServer::Request& request,
            HttpServer::Response& response,
            HttpServer::HandlerContext&
        ){
            if (request.path == "/slow"){
                slow_started = true;
                gate.started.notify();
                gate.wait_for_release(HTTP_TEST_WAIT);
            }
            response.status = 200;
            response.body = request.path;
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        const auto expected_response = [](const std::string& body){
            return
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: " + std::to_string(body.size()) + "\r\n"
                "Connection: keep-alive\r\n"
                "\r\n" + body;
        };

        std::string error;
        TestClient slow_client(m_thread_pool);
        TestClient fast_client(m_thread_pool);
        if (!slow_client.connect(port)){
            error = "The first client did not connect";
        }else if (!slow_client.send_all(
            "POST /slow HTTP/1.1\r\n"
            "Content-Length: 1\r\n"
            "\r\n"
            "x"
        )){
            error = "The first client did not send the request";
        }else if (!gate.started.wait_for(
            HTTP_TEST_WAIT,
            [&slow_started]{ return slow_started.load(); }
        )){
            error = "The first client's handler did not start";
        }

        //  The first client's handler is blocked: the second client must
        //  still be served.
        if (error.empty()){
            const std::string expected = expected_response("/fast");
            if (!fast_client.connect(port)){
                error = "The second client did not connect while the first was connected";
            }else if (!fast_client.send_all(
                "POST /fast HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "y"
            )){
                error = "The second client did not send the request";
            }else if (!fast_client.wait_for_bytes(expected.size())
                || fast_client.received_snapshot() != expected
            ){
                error = "The second client did not get its response while the first handler was blocked:\n"
                    + fast_client.received_snapshot();
            }else if (slow_client.received_snapshot() != ""){
                error = "The first client got a response before its handler returned";
            }
        }

        gate.release();

        if (error.empty()){
            const std::string expected = expected_response("/slow");
            if (!slow_client.wait_for_bytes(expected.size())
                || slow_client.received_snapshot() != expected
            ){
                error = "The first client did not get its response:\n" + slow_client.received_snapshot();
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  The server's idle timeout: "IDLE_TIMEOUT" in HttpServer.cpp.
constexpr std::chrono::seconds SERVER_IDLE_TIMEOUT{10};


//  The idle timeout, with three clients at once so the test takes one
//  timeout (about 12 s) instead of three:
//   1. A keep-alive connection that goes quiet after a response is closed
//      after the timeout, with nothing more sent to it.
//   2. A connection stuck in a partial request (headers sent, body not)
//      gets "408 Request Timeout" and is closed.
//   3. A handler that runs longer than the timeout doesn't count as idle
//      time: its connection stays open after the response and serves the
//      next request.
class Test_Http2_IdleTimeout : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        using std::chrono::steady_clock;

        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        //  "/slow" blocks for longer than the idle timeout, or until the
        //  test releases it early after a failure.
        HandlerGate gate;
        auto handler = [&gate](
            const HttpServer::Request& request,
            HttpServer::Response& response,
            HttpServer::HandlerContext&
        ){
            if (request.path == "/slow"){
                gate.wait_for_release(SERVER_IDLE_TIMEOUT + std::chrono::seconds(2));
            }
            response.status = 200;
            response.body = request.path;
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        const auto request = [](const std::string& path){
            return
                "POST " + path + " HTTP/1.1\r\n"
                "Content-Length: 1\r\n"
                "\r\n"
                "x";
        };
        const auto expected_response = [](const std::string& body){
            return
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: " + std::to_string(body.size()) + "\r\n"
                "Connection: keep-alive\r\n"
                "\r\n" + body;
        };
        const auto wait_for_disconnect = [](TestClient& client){
            return client.waiter.wait_for(
                HTTP_TEST_WAIT,
                [&client]{ return client.disconnected.load() >= 1; }
            );
        };

        std::string error;
        TestClient slow_client(m_thread_pool);
        TestClient quiet_client(m_thread_pool);
        TestClient partial_client(m_thread_pool);

        //  Start the slow request first: it takes the longest.
        if (!slow_client.connect(port)){
            error = "The slow client did not connect";
        }else if (!slow_client.send_all(request("/slow"))){
            error = "The slow client did not send its request";
        }

        //   1. The quiet client gets one response, then sends nothing.
        steady_clock::time_point quiet_since;
        if (error.empty()){
            const std::string expected = expected_response("/quiet");
            if (!quiet_client.connect(port)){
                error = "The quiet client did not connect";
            }else if (!quiet_client.send_all(request("/quiet"))){
                error = "The quiet client did not send its request";
            }else if (!quiet_client.wait_for_bytes(expected.size())
                || quiet_client.received_snapshot() != expected
            ){
                error = "The quiet client did not get its response:\n" + quiet_client.received_snapshot();
            }
            quiet_since = steady_clock::now();
        }

        //   2. The partial client sends the headers and 2 of the 5 body
        //      bytes.
        if (error.empty()){
            if (!partial_client.connect(port)){
                error = "The partial client did not connect";
            }else if (!partial_client.send_all(
                "POST /partial HTTP/1.1\r\n"
                "Content-Length: 5\r\n"
                "\r\n"
                "ab"
            )){
                error = "The partial client did not send its partial request";
            }
        }

        if (error.empty()){
            if (!wait_for_disconnect(quiet_client)){
                error = "The server did not close the quiet connection";
            }else if (steady_clock::now() - quiet_since < SERVER_IDLE_TIMEOUT - std::chrono::seconds(1)){
                error = "The server closed the quiet connection before the idle timeout";
            }else if (quiet_client.received_snapshot() != expected_response("/quiet")){
                error = "The server sent more to the quiet connection before closing it:\n"
                    + quiet_client.received_snapshot();
            }
        }

        if (error.empty()){
            const std::string expected =
                "HTTP/1.1 408 Request Timeout\r\n"
                "Content-Length: 36\r\n"
                "Connection: close\r\n"
                "\r\n"
                "The request did not arrive in time.\n";
            if (!wait_for_disconnect(partial_client)){
                error = "The server did not close the partial connection";
            }else if (partial_client.received_snapshot() != expected){
                error = "The partial connection did not get a 408:\n" + partial_client.received_snapshot();
            }
        }

        //   3. The slow client gets its response after the handler ran
        //      longer than the idle timeout, and its connection still
        //      serves the next request.
        if (error.empty()){
            const std::string first = expected_response("/slow");
            const std::string both = first + expected_response("/again");
            if (!slow_client.wait_for_bytes(first.size())
                || slow_client.received_snapshot() != first
            ){
                error = "The slow client did not get its response:\n" + slow_client.received_snapshot();
            }else if (slow_client.disconnected.load() != 0){
                error = "The server closed the slow connection after the handler ran longer than the idle timeout";
            }else if (!slow_client.send_all(request("/again"))){
                error = "The slow client did not send its second request";
            }else if (!slow_client.wait_for_bytes(both.size())
                || slow_client.received_snapshot() != both
            ){
                error = "The slow connection did not serve a second request:\n" + slow_client.received_snapshot();
            }
        }

        gate.release();
        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  HTTP/1.0 does not keep the connection alive: the response must carry
//  "Connection: close", and the server must close the connection after
//  it.
class Test_Http2_Http10 : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.body = "ok\n";
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "GET / HTTP/1.0\r\n"
                "Host: 127.0.0.1\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 3\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "ok\n";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive the full response";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
                }
            }

            if (error.empty() &&
                !client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client]{ return client.disconnected.load() >= 1; }
                )
            ){
                error = "The server did not close the HTTP/1.0 connection";
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  A handler that throws gets turned into a 500 with a fixed body, and
//  the connection is closed.
class Test_Http2_HandlerThrows : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request&, HttpServer::Response&, HttpServer::HandlerContext&){
            throw std::runtime_error("boom");
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "GET / HTTP/1.1\r\n"
                "Host: 127.0.0.1\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 500 Internal Server Error\r\n"
                    "Content-Length: 32\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "The handler threw an exception.\n";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive the full response";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
                }
            }

            if (error.empty() &&
                !client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client]{ return client.disconnected.load() >= 1; }
                )
            ){
                error = "The server did not close the connection";
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  No handler registered: a request gets a 500 and the connection is
//  closed.
class Test_Http2_NoHandler : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        uint16_t port;
        if (!start_server(server, server_listener, HttpServer::Handler{}, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "GET / HTTP/1.1\r\n"
                "Host: 127.0.0.1\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 500 Internal Server Error\r\n"
                    "Content-Length: 26\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "No handler is registered.\n";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive the full response";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
                }
            }

            if (error.empty() &&
                !client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client]{ return client.disconnected.load() >= 1; }
                )
            ){
                error = "The server did not close the connection";
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};


//  A handler can opt a keep-alive request out of keep-alive by setting
//  "response.connection_close": the response carries "Connection: close"
//  and the server closes the connection after it.
class Test_Http2_HandlerRequestsClose : public TestHttpServer{
public:
    using TestHttpServer::TestHttpServer;

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        TestServerListener server_listener;
        HttpServer server(m_thread_pool);
        server.add_listener(server_listener);

        auto handler = [](const HttpServer::Request&, HttpServer::Response& response, HttpServer::HandlerContext&){
            response.status = 200;
            response.body = "bye\n";
            response.connection_close = true;
        };

        uint16_t port;
        if (!start_server(server, server_listener, handler, port)){
            return "Failed to start the server";
        }

        std::string error;
        {
            TestClient client(m_thread_pool);
            if (!client.connect(port)){
                error = "The client did not connect";
            }else if (!client.send_all(
                "GET / HTTP/1.1\r\n"
                "Host: 127.0.0.1\r\n"
                "\r\n"
            )){
                error = "The client did not send the request";
            }else{
                const std::string expected =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "bye\n";
                if (!client.wait_for_bytes(expected.size())){
                    error = "The client did not receive the full response";
                }else if (client.received_snapshot() != expected){
                    error = "Bad response:\n" + client.received_snapshot();
                }
            }

            if (error.empty() &&
                !client.waiter.wait_for(
                    HTTP_TEST_WAIT,
                    [&client]{ return client.disconnected.load() >= 1; }
                )
            ){
                error = "The server did not close the connection";
            }
        }

        server.stop();
        if (!error.empty()){
            return error;
        }
        return true;
    }
};



} //  anonymous namespace


void add_tests_HttpServer(UnitTestDatabase& database, ThreadPool& thread_pool){
    database.add<Test_Http2_PostEcho>(
        thread_pool, "HttpServer - POST request/response with headers, query and body"
    );
    database.add<Test_Http2_PipelinedKeepAlive>(
        thread_pool, "HttpServer - Two pipelined requests on one keep-alive connection"
    );
    database.add<Test_Http2_ConnectionClose>(
        thread_pool, "HttpServer - Connection: close and reconnection"
    );
    database.add<Test_Http2_BadRequest>(
        thread_pool, "HttpServer - Malformed request line"
    );
    database.add<Test_Http2_ChunkedRejected>(
        thread_pool, "HttpServer - Chunked request bodies are rejected"
    );
    database.add<Test_Http2_BodyTooLarge>(
        thread_pool, "HttpServer - Oversized content-length is rejected"
    );
    database.add<Test_Http2_HeadersTooLarge>(
        thread_pool, "HttpServer - An oversized header section is rejected"
    );
    database.add<Test_Http2_BufferCap>(
        thread_pool, "HttpServer - A connection over the buffer cap is closed"
    );
    database.add<Test_Http2_ExpectContinue>(
        thread_pool, "HttpServer - Expect: 100-continue"
    );
    database.add<Test_Http2_DisconnectDuringHandler>(
        thread_pool, "HttpServer - Disconnect while the handler is running"
    );
    database.add<Test_Http2_ReconnectWhileHandlerRunning>(
        thread_pool, "HttpServer - Reconnect while the previous handler is still running"
    );
    database.add<Test_Http2_StopDuringHandler>(
        thread_pool, "HttpServer - stop() while the handler is running"
    );
    database.add<Test_Http2_TwoClientsAtOnce>(
        thread_pool, "HttpServer - Two clients are served at once"
    );
    database.add<Test_Http2_IdleTimeout>(
        thread_pool, "HttpServer - Idle connections are closed, and a stalled request gets a 408"
    );
    database.add<Test_Http2_Http10>(
        thread_pool, "HttpServer - HTTP/1.0 requests are not kept alive"
    );
    database.add<Test_Http2_HandlerThrows>(
        thread_pool, "HttpServer - A throwing handler gets a 500 and the connection is closed"
    );
    database.add<Test_Http2_NoHandler>(
        thread_pool, "HttpServer - A request with no handler registered gets a 500"
    );
    database.add<Test_Http2_HandlerRequestsClose>(
        thread_pool, "HttpServer - A handler can request Connection: close"
    );
}



}
