/*  MCP Types
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The data types of the Model Context Protocol's tool results
 *  (https://modelcontextprotocol.io/specification/2025-06-18).
 *  "McpServer" serializes them into JSON-RPC responses; tool handlers
 *  build them from whatever the tool computed.
 *
 */

#ifndef PokemonAutomation_Common_Mcp_McpTypes_H
#define PokemonAutomation_Common_Mcp_McpTypes_H

#include <string>
#include <vector>

namespace PokemonAutomation{
namespace Mcp{


//  One content block of a tool result.
struct McpContent{
    enum class Type{ TEXT, IMAGE };
    Type type = Type::TEXT;
    std::string text;               //  TEXT
    std::string base64_data;        //  IMAGE
    std::string mime_type;          //  IMAGE, e.g. "image/jpeg"

    static McpContent make_text(std::string text){
        McpContent ret;
        ret.text = std::move(text);
        return ret;
    }

    static McpContent make_image(std::string base64_data, std::string mime_type){
        McpContent ret;
        ret.type = Type::IMAGE;
        ret.base64_data = std::move(base64_data);
        ret.mime_type = std::move(mime_type);
        return ret;
    }
};


//  What a tool returns. `is_error` marks a failure the agent should see
//  and react to (bad arguments, the user has taken control, no video, ...)
//  rather than a protocol error.
struct McpToolResult{
    std::vector<McpContent> content;
    bool is_error = false;

    static McpToolResult text(std::string message){
        McpToolResult ret;
        ret.content.emplace_back(McpContent::make_text(std::move(message)));
        return ret;
    }

    static McpToolResult error(std::string message){
        McpToolResult ret = text(std::move(message));
        ret.is_error = true;
        return ret;
    }
};


}
}
#endif
