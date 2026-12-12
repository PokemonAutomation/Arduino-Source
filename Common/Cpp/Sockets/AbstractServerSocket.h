/*  Abstract Server Socket
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A minimal TCP server with per-connection objects.
 *
 *  It listens on a port and hands each accepted client to its
 *  listeners as an AbstractServerSocketConnection. The server has no
 *  send/receive of its own: all I/O happens on the connection objects
 *  it hands out, so a write that outlives its connection can never
 *  reach a later client's socket.
 *
 *  It serves any number of connections at once. Each connection is
 *  independent: its callbacks carry the connection they are about, and
 *  callbacks for different connections may overlap in time.
 *
 *  By default there is no limit on the number of connections, and in the
 *  POSIX and WinSocket backends each open connection holds a thread.
 *  "set_max_connections()" sets a limit: a client that connects while
 *  the server is at it is closed right away. A server that other
 *  computers can reach should set one.
 *
 *  Lifecycle: destroying the server stops it and closes every live
 *  connection. The shared ownership only guarantees the connection
 *  object's validity: after the server is gone, any use of the object
 *  reports the closed connection (is_open() is false, send() returns
 *  0, close() is a no-op).
 *
 *  Thread safety: "start()", "connections()", "set_max_connections()",
 *  "add_listener()" and "remove_listener()" are safe to call from any
 *  thread. Listener callbacks may be called from any of the backend's
 *  worker threads and may overlap in time; it is always safe to call
 *  "send()"/"close()" on the passed connection from within a
 *  callback. A listener must not remove itself from inside its own
 *  callback ("remove_listener()" would block until the callback
 *  returns).
 *
 */

#ifndef PokemonAutomation_Sockets_AbstractServerSocket_H
#define PokemonAutomation_Sockets_AbstractServerSocket_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/ListenerSet.h"
#include "AbstractServerSocketConnection.h"

namespace PokemonAutomation{



class AbstractServerSocket{
public:
    using ConnectionPtr = std::shared_ptr<AbstractServerSocketConnection>;

    struct Listener{
        //  Called when "start()" finishes.
        //  If successful, "error_message" is empty.
        //  Otherwise, it contains the error message.
        virtual void on_listen_finished(const std::string& error_message){}

        //  A new client connected. Keep "connection" (or a copy of it)
        //  to send on or close it later: it stays valid until the
        //  connection closes, even if this server is destroyed in the
        //  meantime (see AbstractServerSocketConnection).
        virtual void on_connect(ConnectionPtr connection){}

        //  Data arrived on "connection". "data" is only valid for the
        //  duration of this call.
        virtual void on_receive_data(ConnectionPtr connection, const void* data, size_t bytes){}

        //  "connection" was closed by the peer, or the transport
        //  failed. Not called for a connection the application closed
        //  itself with "close()". "error_message" is empty for a clean
        //  peer close.
        virtual void on_disconnect(ConnectionPtr connection, const std::string& error_message){}
    };

    void add_listener(Listener& listener){
        m_listeners.add(listener);
    }
    void remove_listener(Listener& listener){
        m_listeners.remove(listener);
    }


public:
    AbstractServerSocket() = default;
    virtual ~AbstractServerSocket() = default;

    //  Binds to "address" and listens on "port".
    //  Use "0.0.0.0" to accept connections on all interfaces.
    //  Only acts while the server is not running and no start attempt is
    //  still in flight; otherwise it is a no-op. A start that fails (for
    //  example, the port is busy) leaves the server not running, so it
    //  may be retried. The server stops only when it is destroyed.
    virtual void start(const std::string& address, uint16_t port) = 0;

    //  The connections the server is serving, in no particular order.
    //  A connection stays in the list until the server has finished
    //  closing it, which can be shortly after its "close()" returns or
    //  its peer leaves: the list empties once every close has landed.
    //  The pointers are valid for the life of their connections (see
    //  AbstractServerSocketConnection), not just while this call is
    //  running.
    virtual std::vector<ConnectionPtr> connections() = 0;

    //  Limits how many connections the server serves at once, counting
    //  the ones "connections()" lists. A client that connects while the
    //  server is at the limit is closed right away, without any callback.
    //  0, the default, means no limit. Lowering the limit leaves the
    //  connections that are already open alone.
    void set_max_connections(size_t max_connections){
        m_max_connections.store(max_connections, std::memory_order_relaxed);
    }


protected:
    //  Whether a server that serves "connection_count" connections is at
    //  its limit, so that a new client must be closed. Backends call this
    //  for each client they accept.
    bool at_connection_limit(size_t connection_count) const{
        const size_t limit = m_max_connections.load(std::memory_order_relaxed);
        return limit != 0 && connection_count >= limit;
    }


protected:
    ListenerSet<Listener> m_listeners;

private:
    std::atomic<size_t> m_max_connections{0};
};



}
#endif
