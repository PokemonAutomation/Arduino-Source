/*  JSON-RPC 2.0
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "JsonRpc.h"

namespace PokemonAutomation{
namespace Mcp{


bool JsonRpc::parse_request(
    const JsonValue& body,
    JsonRpcRequest& out,
    int& code,
    std::string& error_message
){
    if (!body.is_object()){
        code = int(JsonRpcError::INVALID_REQUEST);
        error_message = "Not a JSON-RPC 2.0 message.";
        return false;
    }
    const JsonObject& msg = body.to_object_throw();

    if (msg.get_string_default("jsonrpc") != "2.0"){
        code = int(JsonRpcError::INVALID_REQUEST);
        error_message = "\"jsonrpc\" must be \"2.0\".";
        return false;
    }

    const std::string* method = msg.get_string("method");
    if (method == nullptr){
        code = int(JsonRpcError::INVALID_REQUEST);
        error_message = "\"method\" must be a string.";
        return false;
    }
    out.method = *method;

    const JsonValue* id = msg.get_value("id");
    if (id != nullptr){
        if (!id->is_string() && !id->is_integer()){
            code = int(JsonRpcError::INVALID_REQUEST);
            error_message = "\"id\" must be a string or an integer.";
            return false;
        }
        out.has_id = true;
        out.id = id->clone();
    }

    const JsonValue* params = msg.get_value("params");
    if (params != nullptr && !params->is_object()){
        code = int(JsonRpcError::INVALID_PARAMS);
        error_message = "\"params\" must be an object.";
        return false;
    }
    if (params != nullptr){
        out.params = params->clone();
    }
    return true;
}


std::string JsonRpc::result_response(const JsonValue& id, const JsonValue& result){
    JsonObject obj;
    obj["jsonrpc"] = JsonValue(std::string("2.0"));
    obj["id"] = id.clone();
    obj["result"] = result.clone();
    return JsonValue(std::move(obj)).dump(-1);
}


std::string JsonRpc::error_response(const JsonValue& id, int code, const std::string& message){
    JsonObject error;
    error["code"] = JsonValue(int64_t(code));
    error["message"] = JsonValue(message);
    JsonObject obj;
    obj["jsonrpc"] = JsonValue(std::string("2.0"));
    obj["id"] = id.clone();
    obj["error"] = JsonValue(std::move(error));
    return JsonValue(std::move(obj)).dump(-1);
}


}
}
