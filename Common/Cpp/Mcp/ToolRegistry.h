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
#include <string>
#include <vector>
#include "Common/Cpp/Json/JsonValue.h"
#include "McpTypes.h"

namespace PokemonAutomation{
namespace Mcp{


//  One registered tool.
struct McpTool{
    std::string name;
    std::string description;
    //  A JSON Schema object; null for a tool with no arguments.
    JsonValue input_schema;
    //  Runs on the server's handler thread and may block (for example,
    //  while inputs execute on the program thread).
    std::function<McpToolResult(const JsonValue& arguments)> handler;
};


class ToolRegistry{
public:
    //  Adds a tool. Tools must be added before the first request is
    //  handled (the registry is read-only afterwards).
    void add_tool(
        std::string name,
        std::string description,
        JsonValue input_schema,
        std::function<McpToolResult(const JsonValue&)> handler
    );

    const McpTool* find(const std::string& name) const;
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
    std::vector<McpTool> m_tools;               //  registration order
    std::map<std::string, size_t> m_index;       //  name -> m_tools index
};


}
}
#endif
