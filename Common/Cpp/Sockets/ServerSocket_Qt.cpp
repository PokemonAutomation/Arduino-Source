/*  Server Socket (Qt)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <chrono>
#include <algorithm>
#include <QTcpServer>
#include <QTcpSocket>
#include "Common/Qt/QtThreadPool.h"
#include "Common/Qt/GlobalThreadPoolsQt.h"
#include "ServerSocket_Qt.h"

namespace PokemonAutomation{

size_t ServerSocketConnection_Qt::send(
    const void* data,
    size_t bytes,
    std::chrono::milliseconds timeout
){
    if (!m_open.load(std::memory_order_relaxed)){
        return 0;
    }

    QSharedPointer<SendData> send_data = QSharedPointer<SendData>::create();
    send_data->packet.assign((const char*)data, bytes);
    //  The queued call must keep the shell alive until it runs (or is
    //  discarded with the server), even if the server and the listeners
    //  have already dropped their references.
    send_data->conn = shared_from_this();
    //  "time_point::max()" (the infinite default) is never reached; using
    //  it also avoids overflowing "now() + timeout".
    send_data->deadline =
        (timeout == std::chrono::milliseconds::max())
            ? std::chrono::steady_clock::time_point::max()
            : std::chrono::steady_clock::now() + timeout;

    //  Register the send atomically with respect to
    //  "close()"/"close_for_teardown()": they flip "m_open" under this
    //  same lock before they drain "m_inflight". The packet copy above
    //  can take a while for large payloads, so the m_open check happens
    //  under the lock, not before it. Holding the lock through the emit
    //  as well is what makes the server alive for it: the teardown that
    //  would destroy the server takes this lock first, and any drain
    //  that runs later still finds this send in the list and cancels it
    //  (waking the wait below), even if the queued write is then
    //  discarded with the server.
    bool registered;
    {
        std::lock_guard<RecursiveMutex> lg(m_lock);
        registered = m_open.load(std::memory_order_relaxed);
        if (registered){
            m_inflight.push_back(send_data);
            m_server->queue_send(send_data);
        }
    }
    if (!registered){
        return 0;
    }

    //  Wait for the server's event thread to finish writing the packet,
    //  or for "close()"/"close_for_teardown()" to cancel the send. A
    //  finite "timeout" waits for the deadline plus 1 s of queueing
    //  margin: the write loop stops at the deadline, so anything beyond
    //  that is just the queued call waiting to start.
    //
    //  The infinite default waits without a time bound. The registration
    //  above is atomic with the close's detach, so "done" is set by
    //  either the event-thread write loop (which stops at the deadline,
    //  on a socket error, or when Qt's userspace buffer accepts the
    //  packet; it runs before the queued server destruction, since the
    //  event loop is FIFO) or by the close cancelling the registered
    //  send - even when Qt discards the queued write loop with the
    //  server - so the wait always ends. The shared ownership keeps the
    //  packet (and the shell) alive until the queued call runs (or is
    //  discarded with the server).
    {
        std::unique_lock<Mutex> lg(send_data->lock);
        if (timeout == std::chrono::milliseconds::max()){
            send_data->cv.wait(
                lg,
                [&send_data]{ return send_data->done; }
            );
        }else{
            send_data->cv.wait_for(
                lg,
                timeout + std::chrono::milliseconds(1000),
                [&send_data]{ return send_data->done; }
            );
        }
    }

    return send_data->bytes_sent;
}

void ServerSocketConnection_Qt::close(){
    //  "m_lock" spans the whole close: "close_for_teardown()" takes it
    //  before the server is destroyed, so if we claim the close the
    //  server is alive for the queued call below - and if we do not
    //  claim it, someone already did.
    std::lock_guard<RecursiveMutex> lg(m_lock);
    if (m_close_requested.exchange(true)){
        return;
    }
    m_open.store(false, std::memory_order_release);
    //  Cancel the in-flight "send()" calls so their callers return
    //  promptly with the best-effort byte count. The connection itself
    //  is closed by the queued call below, which "close()" does not
    //  wait for (the state updates when it runs on the event thread).
    drain_inflight_sends();
    m_server->close_connection_on(shared_from_this());
}

void ServerSocketConnection_Qt::close_for_teardown(){
    std::lock_guard<RecursiveMutex> lg(m_lock);
    m_close_requested.store(true, std::memory_order_release);
    m_open.store(false, std::memory_order_release);
    drain_inflight_sends();
}


void ServerSocket_Qt::start(const std::string& address, uint16_t port){
    bool starting;
    {
        std::lock_guard<Mutex> lg(m_lock);
        starting =
            (m_state.load(std::memory_order_relaxed) == State::NOT_RUNNING)
            && m_server == nullptr
            && !m_starting;
        //  Only claim the "starting" flag when we actually start: a
        //  rejected call (server already running, or another start()
        //  still in flight) must not leave "m_starting" true -
        //  "close_and_wait()" waits on "!m_starting", so a stale flag
        //  would deadlock the destructor.
        if (starting){
            m_starting = true;
        }
    }
    if (!starting){
        return;
    }

    m_listen_error = "";
    QTcpServer* server = nullptr;
    try{
        server = static_cast<QTcpServer*>(
            GlobalThreadPools::qt_event_threadpool().add_object(
                [this, address, port]{
                    return make_server(address, port);
                }
            )
        );
    }catch (...){
        {
            std::lock_guard<Mutex> lg(m_lock);
            m_starting = false;
            m_cv.notify_all();
        }
        m_listeners.run_method(&Listener::on_listen_finished, "Failed to start the listener.");
        throw;
    }
    bool listening = false;
    bool destructing = false;
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_starting = false;
        destructing =
            (m_state.load(std::memory_order_relaxed) == State::DESTRUCTING);
        m_server = server;
        if (destructing){
            //  "close_and_wait()" is already in progress: it will destroy
            //  the server we just created. Leave the state for it.
        }else{
            listening = m_listen_error.empty();
            m_state.store(
                listening ? State::LISTENING : State::NOT_RUNNING,
                std::memory_order_release
            );
        }
        m_cv.notify_all();
    }

    if (!destructing && !listening){
        //  The listen failed. Destroy the server now, leaving the object
        //  exactly as it was before this start() (no "m_server", state
        //  NOT_RUNNING), so the caller's start-retry loop can immediately
        //  try another port. The other backends behave the same: a failed
        //  listen leaves no listener behind. If "close_and_wait()" raced
        //  us, it has already claimed "m_server", and the pool's lookup
        //  makes the second destruction a no-op.
        GlobalThreadPools::qt_event_threadpool().remove_object(server);
        std::lock_guard<Mutex> lg(m_lock);
        m_server = nullptr;
    }

    m_listeners.run_method(&Listener::on_listen_finished, m_listen_error);
}

void ServerSocket_Qt::close_connection_on(std::shared_ptr<ServerSocketConnection_Qt> connection){
    //  Called from the shell's "close()" with the shell's lock held:
    //  only enqueue the abort; the shell does not wait for it. The signal
    //  carries the connection, so the call closes this connection's
    //  socket and no other, and keeps the shell alive until it runs.
    emit internal_close_connection(std::move(connection));
}

void ServerSocket_Qt::close_and_wait() noexcept{
    std::vector<std::shared_ptr<ServerSocketConnection_Qt>> closing;
    QTcpServer* server;
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (m_server == nullptr && !m_starting){
            //  Never started, or already closed.
            return;
        }
        m_state.store(State::DESTRUCTING, std::memory_order_release);
    }

    {
        std::lock_guard<Mutex> lg(m_lock);
        closing = std::move(m_connections);
        m_connections.clear();
    }
    for (const auto& connection : closing){
        //  Close the connection (inert from now on; its object outlives
        //  the server) and cancel its in-flight sends, so their callers
        //  return promptly with the best-effort byte count.
        connection->close_for_teardown();
    }

    //  Wait for an in-flight "start()" to finish so we destroy the
    //  server it creates.
    {
        std::unique_lock<Mutex> lg(m_lock);
        m_cv.wait(lg, [this]{
            return !m_starting;
        });
        server = m_server;
        m_server = nullptr;
    }
    if (server == nullptr){
        //  "start()" failed or was never reached: nothing to destroy.
        std::lock_guard<Mutex> lg(m_lock);
        m_state.store(State::NOT_RUNNING, std::memory_order_release);
        return;
    }

    //  Destroy the server on its event thread. This blocks until the
    //  destruction has happened.
    GlobalThreadPools::qt_event_threadpool().remove_object(server);

    std::lock_guard<Mutex> lg(m_lock);
    m_state.store(State::NOT_RUNNING, std::memory_order_release);
}

void ServerSocket_Qt::on_new_connection(){
    QTcpServer* server;
    {
        std::lock_guard<Mutex> lg(m_lock);
        server = m_server;
    }
    if (server == nullptr){
        return;
    }

    while (true){
        QTcpSocket* sock = server->nextPendingConnection();
        if (sock == nullptr){
            break;
        }
        //  The connection socket lives with the server, so
        //  "close_and_wait()" destroys it on the event thread.
        sock->setParent(server);

        //  Plain "new" + wrap, not make_shared: the constructor is
        //  private, and this call site is in the friend.
        auto typed_conn = std::shared_ptr<ServerSocketConnection_Qt>(
            new ServerSocketConnection_Qt(*this, sock)
        );
        bool accepted;
        {
            std::lock_guard<Mutex> lg(m_lock);
            accepted = m_state.load(std::memory_order_relaxed) == State::LISTENING
                && !at_connection_limit(m_connections.size());
            if (accepted){
                m_connections.push_back(typed_conn);
            }
        }

        if (!accepted){
            //  The server is shutting down, or it is at its connection
            //  limit: close the new client right away.
            sock->abort();
            //  The socket is never used again: delete it now rather than
            //  with the server.
            sock->deleteLater();
            continue;
        }
        const ConnectionPtr conn = typed_conn;

        //  readyRead only fires once per delivery, and more than one
        //  buffer's worth of data may be waiting, so read until the socket
        //  has no more data available.
        auto read_available_data = [this, conn, typed_conn]{
            while (true){
                QTcpSocket* s = typed_conn->socket();
                qint64 available = s->bytesAvailable();
                if (available <= 0){
                    break;
                }

                constexpr size_t BUFFER_SIZE = 4096;
                char buffer[BUFFER_SIZE];
                qint64 bytes = s->read(buffer, std::min<qint64>(BUFFER_SIZE, available));
                if (bytes <= 0){
                    break;
                }

                //  The connection may have been closed while we were
                //  reading: only dispatch the data while the server still
                //  serves it.
                bool still_served;
                {
                    std::lock_guard<Mutex> lg(m_lock);
                    still_served = std::find(
                        m_connections.begin(), m_connections.end(), typed_conn
                    ) != m_connections.end();
                }
                if (!still_served){
                    break;
                }
                m_listeners.run_method(&Listener::on_receive_data, conn, buffer, bytes);
            }
        };
        QObject::connect(sock, &QAbstractSocket::readyRead, sock, read_available_data);
        QObject::connect(
            sock, &QAbstractSocket::disconnected,
            sock, [this, typed_conn]{
                connection_lost(typed_conn, "Connection closed by client.");
            }
        );
        QObject::connect(
            sock, &QAbstractSocket::errorOccurred,
            sock, [this, typed_conn](QAbstractSocket::SocketError){
                connection_lost(typed_conn, typed_conn->socket()->errorString().toStdString());
            }
        );

        m_listeners.run_method(&Listener::on_connect, conn);
    }
}

bool ServerSocket_Qt::remove_connection(const ServerSocketConnection_Qt* connection){
    auto it = std::find_if(
        m_connections.begin(), m_connections.end(),
        [connection](const std::shared_ptr<ServerSocketConnection_Qt>& item){
            return item.get() == connection;
        }
    );
    if (it == m_connections.end()){
        return false;
    }
    m_connections.erase(it);
    return true;
}

void ServerSocket_Qt::connection_lost(
    const std::shared_ptr<ServerSocketConnection_Qt>& connection,
    const std::string& error_message
){
    bool removed;
    bool report;
    {
        std::lock_guard<Mutex> lg(m_lock);
        //  The first callback for a connection wins; duplicates, and
        //  callbacks for a connection the application already closed,
        //  find it gone and return without reporting.
        removed = remove_connection(connection.get());
        report = removed && !connection->close_requested();
    }

    if (removed){
        //  The connection is dead from the application's point of view,
        //  even though the object outlives this (and the server).
        connection->mark_closed();
        if (report){
            m_listeners.run_method(&Listener::on_disconnect, ConnectionPtr(connection), error_message);
        }
    }

    //  The socket is no longer tracked (it was removed above, or by an
    //  earlier close), so it can be released: schedule its deletion on
    //  the event thread (this runs on it). deleteLater() is idempotent,
    //  so a duplicate signal for the same socket is harmless.
    connection->socket()->deleteLater();
}

void ServerSocket_Qt::on_close_connection(const std::shared_ptr<ServerSocketConnection_Qt>& connection){
    bool removed;
    {
        std::lock_guard<Mutex> lg(m_lock);
        //  The connection may already be gone: the peer closed it, or the
        //  destructor tore it down first. Then there is nothing to abort.
        removed = remove_connection(connection.get());
    }
    if (removed){
        //  Close the connection without draining the receive queue:
        //  the kernel is free to reset it while the peer is still
        //  sending, and that is acceptable - the close contract is that
        //  in-flight operations stop promptly, not that the peer's
        //  pre-close data is delivered.
        //
        //  disconnectFromHost(), not abort(): abort() discards the
        //  pending write buffer, so data we wrote but the OS has not
        //  sent yet would be lost; disconnectFromHost() flushes it and
        //  sends the FIN. It is a no-op if the peer already closed the
        //  socket. No new signal connections are needed: the socket's
        //  original "disconnected"/"errorOccurred" handlers
        //  (connection_lost()) delete it once the close completes, and
        //  they are safe to run after this close (the listener is not
        //  called again, since the close was requested from our side),
        //  while the readyRead dispatcher already stops dispatching,
        //  since the connection was removed above.
        connection->socket()->disconnectFromHost();
    }
}

void ServerSocket_Qt::on_send(QSharedPointer<ServerSocketConnection_Qt::SendData> send_data){
    ServerSocketConnection_Qt* conn = send_data->conn.get();
    QTcpSocket* sock = nullptr;
    {
        std::lock_guard<Mutex> lg(m_lock);
        //  The server must still serve the connection this send was
        //  queued for: the socket of a closed connection may already be
        //  scheduled for deletion.
        for (const auto& connection : m_connections){
            if (connection.get() == conn){
                sock = conn->socket();
                break;
            }
        }
    }

    {
        std::lock_guard<Mutex> lg(send_data->lock);
        if (send_data->cancelled){
            //  "close()"/"close_for_teardown()" already cancelled this
            //  send and woken its caller; finish without writing.
            return;
        }
    }

    size_t bytes_sent = 0;
    if (sock != nullptr){
        const char* ptr = send_data->packet.data();
        size_t remaining = send_data->packet.size();
        //  The deadline keeps a client that never reads from pinning
        //  this event thread forever (which would also block
        //  "close_and_wait()").
        while (
            remaining > 0
            && sock->state() == QAbstractSocket::ConnectedState
            && std::chrono::steady_clock::now() < send_data->deadline
        ){
            {
                std::lock_guard<Mutex> lg(send_data->lock);
                if (send_data->cancelled){
                    //  Cancelled mid-write; the caller has already been
                    //  woken with the count written so far.
                    break;
                }
            }
            qint64 current_sent = sock->write(ptr, remaining);
            if (current_sent <= 0){
                //  The kernel's send buffer is full. Wait for some of it
                //  to drain, then try again.
                sock->waitForBytesWritten(10);
                continue;
            }
            ptr += current_sent;
            remaining -= (size_t)current_sent;
            //  Track the running count, so a close that cancels this
            //  send mid-write reports the bytes written so far.
            {
                std::lock_guard<Mutex> lg(send_data->lock);
                send_data->bytes_sent = send_data->packet.size() - remaining;
            }
        }
        bytes_sent = send_data->packet.size() - remaining;
    }

    //  The queued call keeps the connection alive until it runs, even if
    //  the server (and the listeners) dropped their references.
    conn->finish_send(send_data, bytes_sent);
}

std::unique_ptr<QTcpServer> ServerSocket_Qt::make_server(const std::string& address, uint16_t port){
    auto server = std::make_unique<QTcpServer>();
    if (!server->listen(QHostAddress(QString::fromStdString(address)), port)){
        std::lock_guard<Mutex> lg(m_lock);
        m_listen_error = server->errorString().toStdString();
    }

    //  Auto-connection, on purpose: when the caller is the event thread
    //  (a listener callback calling "send()"/"close()"), the handler runs
    //  inline inside the emit, so the call cannot deadlock waiting for
    //  its own queued event; the shell's lock is recursive for that
    //  re-entry. From another thread the call is queued. "send()" and
    //  "close()" hold the shell's lock through the emit: the teardown
    //  takes that same lock before it destroys the server, so the server
    //  is alive for the emit, and any drain that runs later still finds
    //  the send in the list and wakes its wait.
    QObject::connect(
        this, &ServerSocket_Qt::internal_send,
        server.get(), [this](QSharedPointer<ServerSocketConnection_Qt::SendData> send_data){
            on_send(send_data);
        }
    );
    QObject::connect(
        this, &ServerSocket_Qt::internal_close_connection,
        server.get(), [this](std::shared_ptr<ServerSocketConnection_Qt> connection){
            on_close_connection(connection);
        }
    );
    QObject::connect(
        server.get(), &QTcpServer::newConnection,
        server.get(), [this]{
            on_new_connection();
        }
    );

    return server;
}

}
