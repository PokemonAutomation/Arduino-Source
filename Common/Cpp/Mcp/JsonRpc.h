/*  JSON-RPC 2.0
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The JSON-RPC 2.0 message format that MCP rides on
 *  (https://www.jsonrpc.org/specification). Only what an MCP server
 *  needs: parsing requests, and serializing the result/error
 *  responses such a server sends.
 *
 */

#ifndef PokemonAutomation_Common_Mcp_JsonRpc_H
#define PokemonAutomation_Common_Mcp_JsonRpc_H

#include <string>
#include "Common/Cpp/Json/JsonObject.h"

namespace PokemonAutomation{
namespace Mcp{


//  JSON-RPC 2.0 error codes.
enum class JsonRpcError{
    PARSE_ERROR       = -32700,
    INVALID_REQUEST   = -32600,
    METHOD_NOT_FOUND  = -32601,
    INVALID_PARAMS    = -32602,
    INTERNAL_ERROR    = -32603,
};


//  One JSON-RPC 2.0 request, parsed out of a client body.
struct JsonRpcRequest{
    //  False for a notification (no "id"); such requests get no response.
    bool has_id = false;
    //  The "id" verbatim: a string or an integer.
    JsonValue id;
    std::string method;
    //  The "params" object; null when absent.
    JsonValue params;
};


class JsonRpc{
public:
    //  Parses one JSON-RPC 2.0 request. Returns true on success; on
    //  failure returns false and sets ("code", "message").
    static bool parse_request(
        const JsonValue& body,
        JsonRpcRequest& out,
        int& code,
        std::string& error_message
    );

    //  Serializes a response. "id" is echoed back exactly as received.
    //  A null "id" serializes as JSON null (failed parse, no request id).
    static std::string result_response(const JsonValue& id, const JsonValue& result);
    static std::string error_response(const JsonValue& id, int code, const std::string& message);
};


}
}
#endif
