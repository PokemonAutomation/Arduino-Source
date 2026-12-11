/*  MCP Server Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_McpServer_Tests_H
#define PokemonAutomation_McpServer_Tests_H

namespace PokemonAutomation{

class ThreadPool;
class UnitTestDatabase;


//  Loopback tests that run a real "HttpServer" with an "McpServer"
//  handler on 127.0.0.1 and drive it with raw "ClientSocket" clients:
//  the initialize handshake, sessions, tools/list, tools/call with
//  argument validation, batches, notifications, and the security
//  checks (Bearer token, Origin, Host). `thread_pool` runs the server
//  and the test workers; it must be a long-lived pool (e.g.
//  `GlobalThreadPools::unlimited_normal()`).
void add_tests_McpServer(UnitTestDatabase& database, ThreadPool& thread_pool);


}
#endif
