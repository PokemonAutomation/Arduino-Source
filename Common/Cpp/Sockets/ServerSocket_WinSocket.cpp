/*  Server Socket (Windows)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef _WIN32

#include <cstring>
#include <mutex>
#include <chrono>
#include <thread>
#include <iostream>
#include <algorithm>
#include <iterator>
#include <winsock2.h>
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "ServerSocket_WinSocket.h"

#pragma comment(lib, "Ws2_32.lib")

namespace PokemonAutomation{

//  How long the accept loop waits for a new client before it checks the
//  server's state and joins finished connections again.
constexpr std::chrono::microseconds ACCEPT_POLL_INTERVAL(10000);

size_t ServerSocketConnection_WinSocket::send(
    const void* data,
    size_t bytes,
    std::chrono::milliseconds timeout
){
    if (!m_open.load(std::memory_order_relaxed)){
        return 0;
    }
    std::lock_guard<Mutex> lg(m_send_lock);
    if (!m_open.load(std::memory_order_relaxed)){
        return 0;
    }

    const char* ptr = (const char*)data;
    size_t sent = 0;

    //  "time_point::max()" (the infinite default) is never reached; using
    //  it also avoids overflowing "now() + timeout".
    const std::chrono::steady_clock::time_point deadline =
        (timeout == std::chrono::milliseconds::max())
            ? std::chrono::steady_clock::time_point::max()
            : std::chrono::steady_clock::now() + timeout;

    while (bytes > 0){
        //  The connection may have closed (by either side) since the last
        //  iteration: this write must stop rather than reach a dead
        //  socket. The socket is only written to while this object still
        //  owns it - once take_fd() has handed it off, the system may
        //  have reused the handle for a different socket.
        if (!m_open.load(std::memory_order_relaxed)){
            return sent;
        }
        const SOCKET fd = m_client.load(std::memory_order_acquire);
        if (fd == INVALID_SOCKET){
            return sent;
        }
        if (std::chrono::steady_clock::now() >= deadline){
            //  The deadline elapsed with bytes still unwritten; the
            //  connection is still fine, so just report the partial count.
            return sent;
        }

        //  "::send" takes an "int" length, so chunk the send the same
        //  way the WinSocket client does; sending a payload larger than
        //  2 GiB in one call would wrap the length negative.
        constexpr size_t BLOCK_SIZE = (size_t)1 << 30;
        const int current = (int)std::min<size_t>(bytes, BLOCK_SIZE);
        int current_sent = ::send(fd, ptr, current, 0);
        if (current_sent != SOCKET_ERROR){
            sent += (size_t)current_sent;
            ptr += current_sent;
            bytes -= (size_t)current_sent;
            continue;
        }

        int error = WSAGetLastError();
        if (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS){
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        //  WSAECONNRESET, WSAENOTCONN, or any other error: the
        //  connection is gone; report the bytes written so far.
        return sent;
    }

    return sent;
}
//  The connection thread's exit sequence for a socket the shell still
//  owns: if the close was initiated by the application (or the server's
//  teardown) rather than by the peer, send the FIN first, then close.
//  Only the connection thread calls this: it is the thread that reads
//  the socket, so no other thread can be using the handle while it is
//  shut down and closed. The receive queue is not drained: the kernel
//  is free to reset the connection while the peer is still sending,
//  and the close contract is that in-flight operations stop promptly,
//  not that the peer's pre-close data is delivered.
static void finish_socket_close(SOCKET socket, bool app_close){
    if (app_close){
        ::shutdown(socket, SD_BOTH);
    }
    ::closesocket(socket);
}

void ServerSocketConnection_WinSocket::close(){
    if (m_close_requested.exchange(true)){
        return;
    }
    m_open.store(false, std::memory_order_release);
    //  The connection thread performs the actual close: when it exits
    //  it shuts the socket down and closes it. close() itself makes no
    //  socket call: it may run on that thread (a listener callback),
    //  and by the time it runs the transport may have already closed
    //  the fd, in which case the system may have handed that handle to
    //  a different socket - any socket call here could reach the other
    //  socket instead. Handing the fd off to this object would be
    //  worse: no one else would then close it, and the handle would
    //  leak.
}
void ServerSocketConnection_WinSocket::start_thread(ThreadPool& thread_pool){
    m_thread = thread_pool.dispatch([this]{
        thread_loop();
    });
}

void ServerSocketConnection_WinSocket::thread_loop(){
    SOCKET socket = m_client.load(std::memory_order_acquire);

    if (!m_open.load(std::memory_order_relaxed)){
        //  Closed before this thread started (teardown, or the
        //  application via connections()): drop the socket; there is
        //  nothing to report.
        const bool app_close = m_close_requested.load(std::memory_order_relaxed);
        const SOCKET owned = take_fd();
        if (owned != INVALID_SOCKET){
            finish_socket_close(owned, app_close);
        }
        return;
    }

    //  The server's m_connections entry keeps this object alive for the
    //  whole thread, so "shared_from_this()" is valid here.
    const AbstractServerSocket::ConnectionPtr self = shared_from_this();
    m_server->report_connect(self);

    constexpr size_t BUFFER_SIZE = 4096;
    char buffer[BUFFER_SIZE];
    std::string error;

    while (m_open.load(std::memory_order_relaxed)){
        //  The socket is non-blocking, so this returns immediately. It is
        //  deliberately called without holding any lock: the liveness
        //  check above and the result handling below are the only parts
        //  that need one, and no socket call should stretch it.
        int bytes = ::recv(socket, buffer, (int)BUFFER_SIZE, 0);

        if (bytes > 0){
            //  The application may have closed the connection while we
            //  were reading: only dispatch the data if it is still open.
            if (m_open.load(std::memory_order_relaxed)){
                m_server->report_receive(self, buffer, (size_t)bytes);
            }
            continue;
        }

        if (bytes == SOCKET_ERROR){
            int error_no = WSAGetLastError();
            if (error_no == WSAEWOULDBLOCK || error_no == WSAEINPROGRESS){
                //  No data yet.
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            if (error_no == WSAEINTR){
                continue;
            }
            //  WSAECONNRESET, or any other error: the connection is
            //  gone. (An application-side close() also lands here, via
            //  ::shutdown: it makes recv fail or return 0, and the
            //  close_requested() check below suppresses the report.)
            error = "Receive error (WSA Error Code " + std::to_string(error_no) + ")";
        }else{
            //  The peer closed the connection.
            error = "Connection closed by client.";
        }
        break;
    }

    //  Make the connection inert. Either way, the object outlives the
    //  server. This thread is the only one that reads the socket, and the
    //  only one that closes it: close() never touches the handle, so by
    //  the time it exits no other thread can be using it.
    const bool app_close = m_close_requested.load(std::memory_order_relaxed);
    m_open.store(false, std::memory_order_release);
    const SOCKET owned = take_fd();
    if (owned != INVALID_SOCKET){
        finish_socket_close(owned, app_close);
    }
    if (!app_close){
        m_server->report_disconnect(self, error);
    }
}






void ServerSocket_WinSocket::ensure_wsa_started(){
    static std::once_flag flag;
    std::call_once(flag, [](){
        WSADATA wsa_data;
        int ret = WSAStartup(MAKEWORD(2, 2), &wsa_data);
        if (ret != 0){
            try{
                std::cout << "WSAStartup() failed: WSA Error Code = " << ret << std::endl;
            }catch (...){}
        }
    });
}

ServerSocket_WinSocket::ServerSocket_WinSocket(ThreadPool& thread_pool)
    : m_thread_pool(thread_pool)
{}

void ServerSocket_WinSocket::start(const std::string& address, uint16_t port){
    //  Winsock has to be started before any of its functions can be
    //  used. Call it here, on the calling thread, so it is done before
    //  any socket is created (a client created right after "start()"
    //  must be able to use Winsock even before the listener thread has
    //  run).
    ensure_wsa_started();

    {
        std::lock_guard<Mutex> lg(m_lock);
        if (m_starting ||
            m_task_alive ||
            m_state.load(std::memory_order_relaxed) != State::NOT_RUNNING
        ){
            return;
        }
        m_starting = true;
        m_task_alive = true;
    }

    //  Use the plain dispatch() rather than dispatch_now_blocking():
    //  start() may be called from a thread that is itself running on
    //  this pool, and blocking here until a pool thread is free could
    //  deadlock a capped pool.
    try{
        AsyncTask task = m_thread_pool.dispatch([=, this]{
            accept_thread_loop(address, port);
        });
        //  The slot's previous occupant (if any) is a failed attempt:
        //  start() is a no-op while a task is alive, so it has already
        //  exited and its join at replacement is instant. The live task
        //  is joined by close_and_wait().
        m_accept_thread = std::move(task);
    }catch (...){
        {
            std::lock_guard<Mutex> lg(m_lock);
            m_starting = false;
            m_task_alive = false;
            m_cv.notify_all();
        }
        m_listeners.run_method(
            &Listener::on_listen_finished,
            "Failed to start the listener thread."
        );
        throw;
    }

    {
        std::lock_guard<Mutex> lg(m_lock);
        m_starting = false;
        m_cv.notify_all();
    }
}

void ServerSocket_WinSocket::close_and_wait() noexcept{
    {
        std::unique_lock<Mutex> lg(m_lock);
        //  Wait for an in-progress start() to publish the listener task
        //  before we take the task slots.
        m_cv.wait(lg, [&]{ return !m_starting; });
        if (m_state.load(std::memory_order_relaxed) != State::NOT_RUNNING){
            m_state.store(State::DESTRUCTING, std::memory_order_release);
            m_closing++;
        }
    }

    bool drain = false;
    {
        std::lock_guard<Mutex> lg(m_lock);
        drain = (m_closing == 1);
    }
    if (!drain){
        //  Either nothing was running (m_closing == 0), or another
        //  close_and_wait() is already draining the threads (m_closing >
        //  1). In the second case, wait for it to finish.
        std::unique_lock<Mutex> lg(m_lock);
        m_cv.wait(lg, [&]{
            return m_state.load(std::memory_order_relaxed) == State::NOT_RUNNING;
        });
        return;
    }

    //  Join the accept thread first: it notices the new state within a
    //  few milliseconds and exits, so no connection is added after this.
    AsyncTask accept_thread;
    accept_thread = std::move(m_accept_thread);
    accept_thread.wait_and_ignore_exceptions();

    //  Close every connection: it makes its connection thread stop, so
    //  the joins below cannot wait forever. The connection objects
    //  themselves outlive the server (the listeners keep their
    //  references); they only become inert.
    std::vector<std::shared_ptr<ServerSocketConnection_WinSocket>> closing;
    {
        std::lock_guard<Mutex> lg(m_lock);
        closing = m_connections;
    }
    for (const auto& connection : closing){
        connection->close();
    }
    //  Join the connection threads before dropping m_connections: the
    //  list is what keeps each connection alive while its thread runs.
    for (const auto& connection : closing){
        connection->wait_thread();
    }

    {
        std::lock_guard<Mutex> lg(m_lock);
        m_connections.clear();
        m_state.store(State::NOT_RUNNING, std::memory_order_release);
        m_task_alive = false;
        m_closing = 0;
        m_cv.notify_all();
    }
}

std::vector<AbstractServerSocket::ConnectionPtr> ServerSocket_WinSocket::connections(){
    std::lock_guard<Mutex> lg(m_lock);
    return std::vector<ConnectionPtr>(m_connections.begin(), m_connections.end());
}

void ServerSocket_WinSocket::listen_failed(const std::string& error){
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_task_alive = false;
    }
    m_listeners.run_method(&Listener::on_listen_finished, error);
}

void ServerSocket_WinSocket::accept_thread_loop(std::string address, uint16_t port){
    SOCKET listen_socket = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_socket == INVALID_SOCKET){
        listen_failed("socket() failed: WSA Error Code: " + std::to_string(WSAGetLastError()));
        return;
    }

    //  No SO_REUSEADDR: on Windows, that option lets another
    //  socket bind to the same address and port, so a second
    //  server could steal our port.
    u_long non_blocking = 1;
    ioctlsocket(listen_socket, FIONBIO, &non_blocking);

    sockaddr_in server;
    std::memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons(port);
    server.sin_addr.s_addr = inet_addr(address.c_str());

    if (bind(listen_socket, (struct sockaddr*)&server, sizeof(server)) == SOCKET_ERROR){
        int error = WSAGetLastError();
        ::closesocket(listen_socket);
        listen_failed("bind() failed: WSA Error Code: " + std::to_string(error));
        return;
    }

    if (::listen(listen_socket, 16) == SOCKET_ERROR){
        int error = WSAGetLastError();
        ::closesocket(listen_socket);
        listen_failed("listen() failed: WSA Error Code: " + std::to_string(error));
        return;
    }

    std::string start_error;
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (m_state.load(std::memory_order_relaxed) == State::DESTRUCTING){
            //  close_and_wait() won the race: the task was still
            //  starting up when the server was destroyed.
            start_error = "The server was closed before it could start listening.";
        }else{
            m_listen = listen_socket;
            listen_socket = INVALID_SOCKET;
            m_state.store(State::LISTENING, std::memory_order_release);
        }
    }
    if (listen_socket != INVALID_SOCKET){
        ::closesocket(listen_socket);
    }

    if (!start_error.empty()){
        listen_failed(start_error);
        return;
    }

    m_listeners.run_method(&Listener::on_listen_finished, "");

    //  Accept loop. Runs for the whole lifetime of the server: it accepts
    //  every new client, and joins the threads of connections that have
    //  finished.
    while (true){
        SOCKET listen;
        {
            std::lock_guard<Mutex> lg(m_lock);
            State state = m_state.load(std::memory_order_relaxed);
            if (state == State::DESTRUCTING ||
                state == State::NOT_RUNNING
            ){
                break;
            }
            listen = m_listen;
        }
        reap_finished_connections();

        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(listen, &read_set);
        timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = (long)ACCEPT_POLL_INTERVAL.count();
        int ret = ::select(0, &read_set, nullptr, nullptr, &tv);
        if (ret == SOCKET_ERROR){
            if (WSAGetLastError() == WSAEINTR){
                continue;
            }
            break;
        }
        if (ret == 0){
            continue;
        }

        SOCKET client_socket = ::accept(listen, nullptr, nullptr);
        if (client_socket == INVALID_SOCKET){
            int error = WSAGetLastError();
            if (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS){
                continue;
            }
            break;
        }

        //  At the connection limit: close the new client right away.
        bool at_limit;
        {
            std::lock_guard<Mutex> lg(m_lock);
            at_limit = at_connection_limit(m_connections.size());
        }
        if (at_limit){
            ::closesocket(client_socket);
            continue;
        }

        u_long client_non_blocking = 1;
        ioctlsocket(client_socket, FIONBIO, &client_non_blocking);
        //  Plain "new" + wrap, not make_shared: the constructor is
        //  private, and this call site is in the friend.
        auto conn = std::shared_ptr<ServerSocketConnection_WinSocket>(
            new ServerSocketConnection_WinSocket(*this, client_socket)
        );
        {
            std::lock_guard<Mutex> lg(m_lock);
            if (m_state.load(std::memory_order_relaxed) != State::LISTENING){
                //  Torn down while polling. The shell owns the socket
                //  now, so hand it back through the shell instead of
                //  closing the local: the transport never started, so
                //  the shell's take_fd() still returns it.
                conn->mark_closed();
                const SOCKET owned = conn->take_fd();
                if (owned != INVALID_SOCKET){
                    ::closesocket(owned);
                }
                break;
            }
            m_connections.push_back(conn);
        }
        try{
            //  The thread captures "this" raw: the m_connections entry
            //  (added above, and dropped only after the thread is joined)
            //  keeps the connection alive for the whole thread.
            conn->start_thread(m_thread_pool);
        }catch (...){
            //  The connection thread could not be started. Drop this
            //  connection and keep listening. (If the server is being
            //  torn down, close_and_wait() waits for this thread before
            //  it reads m_connections, so the erase cannot race it.)
            {
                std::lock_guard<Mutex> lg(m_lock);
                m_connections.erase(
                    std::remove(m_connections.begin(), m_connections.end(), conn),
                    m_connections.end()
                );
            }
            conn->mark_closed();
            const SOCKET owned = conn->take_fd();
            if (owned != INVALID_SOCKET){
                ::closesocket(owned);
            }
        }
    }

    SOCKET listen;
    {
        std::lock_guard<Mutex> lg(m_lock);
        listen = m_listen;
        m_listen = INVALID_SOCKET;
    }
    if (listen != INVALID_SOCKET){
        ::closesocket(listen);
    }
}

void ServerSocket_WinSocket::reap_finished_connections(){
    //  Only this thread (the accept loop) removes connections while the
    //  server runs, so a connection whose thread has finished stays
    //  finished, and its join below returns at once.
    std::vector<std::shared_ptr<ServerSocketConnection_WinSocket>> finished;
    {
        std::lock_guard<Mutex> lg(m_lock);
        auto first_finished = std::stable_partition(
            m_connections.begin(), m_connections.end(),
            [](const std::shared_ptr<ServerSocketConnection_WinSocket>& connection){
                return !connection->thread_finished();
            }
        );
        finished.assign(
            std::make_move_iterator(first_finished),
            std::make_move_iterator(m_connections.end())
        );
        m_connections.erase(first_finished, m_connections.end());
    }
    for (const auto& connection : finished){
        connection->wait_thread();
    }
}

void ServerSocket_WinSocket::report_connect(const ConnectionPtr& connection){
    m_listeners.run_method(&Listener::on_connect, connection);
}

void ServerSocket_WinSocket::report_receive(const ConnectionPtr& connection, const void* data, size_t bytes){
    m_listeners.run_method(&Listener::on_receive_data, connection, data, bytes);
}

void ServerSocket_WinSocket::report_disconnect(const ConnectionPtr& connection, const std::string& error){
    m_listeners.run_method(&Listener::on_disconnect, connection, error);
}



}
#endif
