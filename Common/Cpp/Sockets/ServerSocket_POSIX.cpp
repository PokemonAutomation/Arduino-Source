/*  Server Socket (POSIX)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#if !_WIN32

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <csignal>
#include <cstring>
#include <chrono>
#include <thread>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "ServerSocket_POSIX.h"

namespace PokemonAutomation{

//  How long the accept loop waits for a new client before it checks the
//  server's state and joins finished connections again.
constexpr std::chrono::milliseconds ACCEPT_POLL_INTERVAL(10);

size_t ServerSocketConnection_POSIX::send(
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
        //  owns it - once take_fd() has handed it off, the kernel may
        //  have reused the number for a different socket.
        if (!m_open.load(std::memory_order_relaxed)){
            return sent;
        }
        const int fd = m_client.load(std::memory_order_acquire);
        if (fd == -1){
            return sent;
        }
        if (std::chrono::steady_clock::now() >= deadline){
            //  The deadline elapsed with bytes still unwritten; the
            //  connection is still fine, so just report the partial count.
            return sent;
        }

        constexpr size_t BLOCK_SIZE = 1 << 30;
        size_t current = std::min(BLOCK_SIZE, bytes);
        ssize_t current_sent = ::send(fd, ptr, current, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (current_sent != -1){
            sent += (size_t)current_sent;
            ptr += current_sent;
            bytes -= (size_t)current_sent;
            continue;
        }

        int error = errno;
        switch (error){
        case EAGAIN:
#if EAGAIN != EWOULDBLOCK
        case EWOULDBLOCK:
#endif
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        default:
            //  EPIPE, ECONNRESET, EBADF, or any other error: the
            //  connection is gone; report the bytes written so far.
            return sent;
        }
    }

    return sent;
}
void ServerSocketConnection_POSIX::close(){
    if (m_close_requested.exchange(true)){
        return;
    }
    m_open.store(false, std::memory_order_release);
    //  The connection thread closes the socket when it exits: it is the
    //  only thread that reads it, and it is the only one that may close
    //  it. close() must not touch the socket at all - it can be called
    //  from a listener callback that runs on that thread, and by the
    //  time it runs the transport may already have closed the fd, in
    //  which case the kernel may have handed that number to a different
    //  socket (a ::shutdown() here would clobber the other socket,
    //  and a close() would leak the one this object owns). POSIX closes
    //  cleanly even with data still queued, so the thread's plain close
    //  is all this connection needs.
}
void ServerSocketConnection_POSIX::start_thread(ThreadPool& thread_pool){
    m_thread = thread_pool.dispatch([this]{
        thread_loop();
    });
}

void ServerSocketConnection_POSIX::thread_loop(){
    int socket = m_client.load(std::memory_order_acquire);

    if (!m_open.load(std::memory_order_relaxed)){
        //  Closed before this thread started (teardown, or the
        //  application via connections()): drop the socket; there is
        //  nothing to report.
        const int owned = take_fd();
        if (owned != -1){
            ::close(owned);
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
        ssize_t bytes = ::recv(socket, buffer, BUFFER_SIZE, 0);

        if (bytes > 0){
            //  The application may have closed the connection while we
            //  were reading: only dispatch the data if it is still open.
            if (m_open.load(std::memory_order_relaxed)){
                m_server->report_receive(self, buffer, (size_t)bytes);
            }
            continue;
        }

        if (bytes == -1){
            int error_no = errno;
            if (error_no == EAGAIN){
                //  No data yet.
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
#if EAGAIN != EWOULDBLOCK
            if (error_no == EWOULDBLOCK){
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
#endif
            if (error_no == EINTR){
                continue;
            }
            //  ECONNRESET, EBADF, or any other error: the connection is
            //  gone. (An application-side close() also lands here, via
            //  ::shutdown: it makes recv return 0 or fail, and the
            //  close_requested() check below suppresses the report.)
            error = "Receive error (errno " + std::to_string(error_no) + "): " + std::string(strerror(error_no));
        }else{
            //  The peer closed the connection.
            error = "Connection closed by client.";
        }
        break;
    }

    //  Make the connection inert. Either way, the object outlives the
    //  server. The socket is only closed while this object still owns
    //  it: close() may have already taken it (and shut it down), and no
    //  one else may.
    const bool app_close = m_close_requested.load(std::memory_order_relaxed);
    m_open.store(false, std::memory_order_release);
    const int owned = take_fd();
    if (owned != -1){
        ::close(owned);
    }
    if (!app_close){
        m_server->report_disconnect(self, error);
    }
}






ServerSocket_POSIX::ServerSocket_POSIX(ThreadPool& thread_pool)
    : m_thread_pool(thread_pool)
{
    //  Ignore SIGPIPE. Handle errors via errno instead
    signal(SIGPIPE, SIG_IGN);
}

void ServerSocket_POSIX::start(const std::string& address, uint16_t port){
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

void ServerSocket_POSIX::close_and_wait() noexcept{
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
    std::vector<std::shared_ptr<ServerSocketConnection_POSIX>> closing;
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

std::vector<AbstractServerSocket::ConnectionPtr> ServerSocket_POSIX::connections(){
    std::lock_guard<Mutex> lg(m_lock);
    return std::vector<ConnectionPtr>(m_connections.begin(), m_connections.end());
}

void ServerSocket_POSIX::listen_failed(const std::string& error){
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_task_alive = false;
    }
    m_listeners.run_method(&Listener::on_listen_finished, error);
}

void ServerSocket_POSIX::accept_thread_loop(std::string address, uint16_t port){
    int listen_socket = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_socket == -1){
        listen_failed("Failed to create the socket: " + std::string(strerror(errno)));
        return;
    }

    int yes = 1;
    setsockopt(listen_socket, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    sockaddr_in server;
    std::memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons(port);
    server.sin_addr.s_addr = inet_addr(address.c_str());

    if (bind(listen_socket, (struct sockaddr*)&server, sizeof(server)) == -1){
        int error = errno;
        ::close(listen_socket);
        listen_failed("Failed to bind the socket: " + std::string(strerror(error)));
        return;
    }

    if (::listen(listen_socket, 16) == -1){
        int error = errno;
        ::close(listen_socket);
        listen_failed("Failed to listen on the socket: " + std::string(strerror(error)));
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
            listen_socket = -1;
            m_state.store(State::LISTENING, std::memory_order_release);
        }
    }
    if (listen_socket != -1){
        ::close(listen_socket);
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
        int listen;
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

        pollfd pf;
        pf.fd = listen;
        pf.events = POLLIN;
        pf.revents = 0;
        int ret = ::poll(&pf, 1, (int)ACCEPT_POLL_INTERVAL.count());
        if (ret == -1){
            if (errno == EINTR){
                continue;
            }
            break;
        }
        if (ret == 0){
            continue;
        }

        int client_socket = ::accept(listen, nullptr, nullptr);
        if (client_socket == -1){
            continue;
        }

        //  At the connection limit: close the new client right away.
        bool at_limit;
        {
            std::lock_guard<Mutex> lg(m_lock);
            at_limit = at_connection_limit(m_connections.size());
        }
        if (at_limit){
            ::close(client_socket);
            continue;
        }

        fcntl(client_socket, F_SETFL, O_NONBLOCK);
        //  Plain "new" + wrap, not make_shared: the constructor is
        //  private, and this call site is in the friend.
        auto conn = std::shared_ptr<ServerSocketConnection_POSIX>(
            new ServerSocketConnection_POSIX(*this, client_socket)
        );
        {
            std::lock_guard<Mutex> lg(m_lock);
            if (m_state.load(std::memory_order_relaxed) != State::LISTENING){
                //  Torn down while polling. The shell owns the socket
                //  now, so hand it back through the shell instead of
                //  closing the local: the transport never started, so
                //  the shell's take_fd() still returns it.
                conn->mark_closed();
                const int owned = conn->take_fd();
                if (owned != -1){
                    ::close(owned);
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
            const int owned = conn->take_fd();
            if (owned != -1){
                ::close(owned);
            }
        }
    }

    int listen;
    {
        std::lock_guard<Mutex> lg(m_lock);
        listen = m_listen;
        m_listen = -1;
    }
    if (listen != -1){
        ::close(listen);
    }
}

void ServerSocket_POSIX::reap_finished_connections(){
    //  Only this thread (the accept loop) removes connections while the
    //  server runs, so a connection whose thread has finished stays
    //  finished, and its join below returns at once.
    std::vector<std::shared_ptr<ServerSocketConnection_POSIX>> finished;
    {
        std::lock_guard<Mutex> lg(m_lock);
        auto first_finished = std::stable_partition(
            m_connections.begin(), m_connections.end(),
            [](const std::shared_ptr<ServerSocketConnection_POSIX>& connection){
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

void ServerSocket_POSIX::report_connect(const ConnectionPtr& connection){
    m_listeners.run_method(&Listener::on_connect, connection);
}

void ServerSocket_POSIX::report_receive(const ConnectionPtr& connection, const void* data, size_t bytes){
    m_listeners.run_method(&Listener::on_receive_data, connection, data, bytes);
}

void ServerSocket_POSIX::report_disconnect(const ConnectionPtr& connection, const std::string& error){
    m_listeners.run_method(&Listener::on_disconnect, connection, error);
}



}
#endif
