/*  Server Socket (Windows)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The WinSocket backend of the per-connection AbstractServerSocket.
 *
 *  One worker thread (from the thread pool) runs the accept loop for the
 *  whole lifetime of the server, and one worker thread per accepted
 *  connection. Each accepted client becomes a
 *  ServerSocketConnection_WinSocket object, which owns the socket's I/O
 *  (send()/close()) and outlives the server as an inert object.
 *
 */

#ifndef PokemonAutomation_ServerSocket_WinSocket_H
#define PokemonAutomation_ServerSocket_WinSocket_H

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <winsock2.h>
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "AbstractServerSocket.h"

namespace PokemonAutomation{


class ThreadPool;
class ServerSocket_WinSocket;


class ServerSocketConnection_WinSocket final
    : public AbstractServerSocketConnection
    , public std::enable_shared_from_this<ServerSocketConnection_WinSocket>
{
public:
    virtual bool is_open() const override{
        return m_open.load(std::memory_order_relaxed);
    }

    virtual size_t send(
        const void* data,
        size_t bytes,
        std::chrono::milliseconds timeout
    ) override;

    virtual void close() override;


private:
    friend class ServerSocket_WinSocket;

    //  Backend internals: the server and this connection's own thread
    //  only.

    //  Constructed by the server on accept, with the accepted socket.
    ServerSocketConnection_WinSocket(ServerSocket_WinSocket& server, SOCKET client_socket)
        : m_server(&server)
        , m_client(client_socket)
    {}

    //  The connection's own thread (dispatched by the server's accept
    //  loop via start_thread()): reports the connection to the listeners
    //  and reads until the peer or the application closes it. It reaches
    //  the listeners through the server's report_*() methods, passing
    //  "shared_from_this()" - which is safe, because the server drops its
    //  m_connections reference only after it has joined this thread.
    void thread_loop();

    //  Dispatches the thread. The server calls this exactly once, right
    //  after it has added the connection to m_connections (which is what
    //  keeps the object alive while thread_loop() runs). Defined in the
    //  .cpp: it needs the complete ThreadPool type.
    void start_thread(ThreadPool& thread_pool);
    //  True once thread_loop() has returned, so the server can join the
    //  thread without waiting. False if the thread never started.
    bool thread_finished() const{
        return m_thread && m_thread.is_finished();
    }
    //  Joins the thread. The server calls this before it drops its
    //  m_connections reference, because that reference is what keeps the
    //  object alive while thread_loop() runs.
    void wait_thread(){
        m_thread.wait_and_ignore_exceptions();
    }

    //  Marks the connection closed without touching the socket. The
    //  server calls this when the connection thread could not be
    //  started, so is_open()/send() report the death.
    void mark_closed(){
        m_open.store(false, std::memory_order_release);
    }

    //  Takes ownership of the accepted socket, returning it, or
    //  INVALID_SOCKET if it has already been taken. The socket is
    //  handed off exactly once - by close() (which then shuts it down,
    //  leaving the transport to close it) or by the transport/
    //  accept-loop paths (which close it straight away). This matters
    //  because the system reuses closed handles immediately: once the
    //  transport has exited and closed its socket, a stale ::shutdown()
    //  or ::closesocket() on the same handle would act on whatever
    //  connection now owns it, not on this one.
    SOCKET take_fd(){
        return m_client.exchange(INVALID_SOCKET, std::memory_order_acq_rel);
    }

    //  The owning server. Dereferenced only from thread_loop(), which the
    //  server's close_and_wait() has joined before the server is
    //  destroyed, so it can never be used after the server's death.
    ServerSocket_WinSocket* m_server;

    //  The accepted socket; INVALID_SOCKET once take_fd() has handed it
    //  off.
    std::atomic<SOCKET> m_client;
    //  The task running thread_loop() (empty if the dispatch failed). It
    //  lives in the connection rather than the server, so the server's
    //  only handle to the connection is its m_connections entry.
    AsyncTask m_thread;
    std::atomic<bool> m_open{true};
    std::atomic<bool> m_close_requested{false};
    //  Serializes logical sends: two concurrent send() calls must not
    //  interleave their bytes on the wire. close()/mark_closed() do not
    //  take it, so a slow send can never block the close.
    Mutex m_send_lock;
};



class ServerSocket_WinSocket final : public AbstractServerSocket{
public:

    ServerSocket_WinSocket(ThreadPool& thread_pool);

    virtual ~ServerSocket_WinSocket(){
        close_and_wait();
    }

    virtual void start(const std::string& address, uint16_t port) override;

    virtual std::vector<ConnectionPtr> connections() override;


private:
    static void ensure_wsa_started();

    //  Stops the server: it stops accepting new connections, closes
    //  every connection, and returns the server to State::NOT_RUNNING so
    //  the object is fully torn down. It blocks until the worker threads
    //  have exited, so it is private and only called by the destructor.
    void close_and_wait() noexcept;

    void accept_thread_loop(std::string address, uint16_t port);

    //  Run by the accept loop: joins the threads of the connections that
    //  have finished and drops them from m_connections.
    void reap_finished_connections();

    //  Called from a connection's thread (its thread_loop()) with that
    //  connection; the connection does the I/O, the server does the
    //  listener dispatch.
    void report_connect(const ConnectionPtr& connection);
    void report_receive(const ConnectionPtr& connection, const void* data, size_t bytes);
    void report_disconnect(const ConnectionPtr& connection, const std::string& error);

    //  A start attempt failed (or the server was torn down while the task
    //  was still starting up): mark the task dead so that a retrying
    //  start() may dispatch a new one, and report the result to the
    //  listeners.
    void listen_failed(const std::string& error);


private:
    friend class ServerSocketConnection_WinSocket;

    //  The backend's internal state machine; not part of the application
    //  API (the listeners and connections() are the observables).
    enum class State{
        NOT_RUNNING,
        LISTENING,
        DESTRUCTING,
    };
    std::atomic<State> m_state{State::NOT_RUNNING};

    ThreadPool& m_thread_pool;
    Mutex m_lock;
    ConditionVariable m_cv;
    //  "m_starting" covers the window between start() claiming the start
    //  and the task being published in m_accept_thread; "m_task_alive"
    //  covers the task's whole life (until it fails, or
    //  "close_and_wait()" joins it). While either is set, start() is a
    //  no-op - so there is never more than one live start task, and a
    //  task that is finally scheduled can only be stale in the sense
    //  that "close_and_wait()" won the race (checked against the state
    //  when it publishes).
    //  m_starting also serializes the writers of m_accept_thread: start()
    //  touches it only inside its m_starting window, and
    //  close_and_wait() waits for "!m_starting" before moving it out.
    bool m_starting = false;
    bool m_task_alive = false;
    int m_closing = 0;

    SOCKET m_listen = INVALID_SOCKET;

    //  The connections being served. The server keeps a reference until
    //  it has joined the connection's thread; listeners keep their own,
    //  so a connection object outlives the server (inert).
    std::vector<std::shared_ptr<ServerSocketConnection_WinSocket>> m_connections;

    //  The start() task: the one live task plus, after a failed attempt,
    //  that attempt's finished task until the next start() replaces it.
    //  start() is a no-op while a task is alive, so a replaced task has
    //  already exited (its join at replacement is instant); the live one
    //  is joined by close_and_wait().
    AsyncTask m_accept_thread;
};



}
#endif
