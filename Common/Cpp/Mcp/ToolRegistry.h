/*  MCP Tool Registry
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Maps a tool name to its description, input schema, and handler.
 *  "McpServer" uses it to answer "tools/list" and to dispatch
 *  "tools/call" to a typed handler - the protocol core never sees the
 *  tool's target classes, and a new tool is one "add_tool()" call.
 *
 */

#ifndef PokemonAutomation_Common_Mcp_ToolRegistry_H
#define PokemonAutomation_Common_Mcp_ToolRegistry_H

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "McpTypes.h"

namespace PokemonAutomation{
namespace Mcp{


//  Tells a tool about the call that it is handling.
class ToolCallContext{
public:
    virtual ~ToolCallContext() = default;

    //  False once the client has cancelled this call or has disconnected.
    //  Nobody gets the result then.
    virtual bool client_is_waiting() const = 0;
};


//  One registered tool.
struct McpTool{
    std::string name;
    std::string description;
    //  A JSON Schema object; null for a tool with no arguments.
    JsonValue input_schema;
    //  Runs on the server's handler thread and may block (for example,
    //  while inputs execute on the program thread).
    std::function<McpToolResult(const JsonValue& arguments, const ToolCallContext& context)> handler;
};


//  All methods are thread-safe, so a tool can be added while a server is
//  handling requests on another thread.
class ToolRegistry{
public:
    //  Adds a tool. Throws std::runtime_error if a tool with this name
    //  is already registered.
    void add_tool(
        std::string name,
        std::string description,
        JsonValue input_schema,
        std::function<McpToolResult(const JsonValue&)> handler
    );
    //  The same for a tool that can take long. It should end early when
    //  "ToolCallContext::client_is_waiting()" turns false.
    void add_tool(
        std::string name,
        std::string description,
        JsonValue input_schema,
        std::function<McpToolResult(const JsonValue&, const ToolCallContext&)> handler
    );

    //  Removes every tool, e.g. to register them again. A handler that is
    //  running keeps its tool until it returns.
    void clear();

    //  Returns the tool named "name", or nullptr if there is none. The
    //  caller shares ownership, so the tool stays valid while its handler
    //  runs, even if more tools are added meanwhile.
    std::shared_ptr<const McpTool> find(const std::string& name) const;
    size_t size() const;

    //  The "tools" array for a tools/list response.
    JsonValue tools_list() const;

    //  Checks "arguments" against "tool.input_schema". Returns an empty
    //  string if valid, otherwise a message such as
    //  "steps[0].hold_ms must be >= 1".
    static std::string validate_arguments(const McpTool& tool, const JsonValue& arguments);

    //  Returns "arguments" with every missing top-level property that
    //  has a schema "default" filled in.
    static JsonValue with_defaults(const McpTool& tool, const JsonValue& arguments);

private:
    //  Guards "m_tools" and "m_index".
    mutable Mutex m_lock;
    std::vector<std::shared_ptr<const McpTool>> m_tools;    //  registration order
    std::map<std::string, size_t> m_index;                  //  name -> m_tools index
};


}
}
#endif
