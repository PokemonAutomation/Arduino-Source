/*  MCP Tool Registry
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include "Common/Cpp/Json/JsonArray.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "ToolRegistry.h"

namespace PokemonAutomation{
namespace Mcp{

namespace{


std::string json_type_name(const JsonValue& value){
    switch (value.type()){
        case JsonType::BOOLEAN:  return "boolean";
        case JsonType::INTEGER:  return "integer";
        case JsonType::FLOAT:    return "number";
        case JsonType::STRING:   return "string";
        case JsonType::ARRAY:    return "array";
        case JsonType::OBJECT:   return "object";
        default:                 return "null";
    }
}

bool matches_type(const std::string& type, const JsonValue& value){
    if (type == "object")  return value.is_object();
    if (type == "array")   return value.is_array();
    if (type == "string")  return value.is_string();
    if (type == "boolean") return value.is_boolean();
    if (type == "null")    return value.is_null();
    if (type == "number")  return value.is_float();
    if (type == "integer"){
        if (value.is_integer()){
            return true;
        }
        //  JSON has one number type; 5.0 is an integer as far as schemas go.
        if (value.is_float()){
            double x = value.to_double_throw();
            return std::isfinite(x) && x == std::floor(x);
        }
        return false;
    }
    return false;
}

std::string number_text(double x){
    std::ostringstream ss;
    //  Full precision, so large values in messages round-trip exactly instead
    //  of showing up as 1.23457e+08.
    ss << std::setprecision(std::numeric_limits<double>::max_digits10);
    ss << x;
    return ss.str();
}

//  "a string", "an integer", "a string or array"
std::string with_article(const std::string& type_list){
    char first = type_list.empty() ? 'x' : type_list[0];
    bool vowel = first == 'a' || first == 'e' || first == 'i' || first == 'o' || first == 'u';
    return (vowel ? "an " : "a ") + type_list;
}

std::string where(const std::string& path){
    return path.empty() ? "arguments" : path;
}


std::string validate_json_schema(const JsonValue& schema, const JsonValue& value, const std::string& path){
    if (!schema.is_object()){
        return "";
    }
    const JsonObject& sch = schema.to_object_throw();

    const JsonValue* any_of = sch.get_value("anyOf");
    if (any_of != nullptr && any_of->is_array()){
        //  Valid if any option accepts the value. Otherwise report the error of
        //  the option with the value's type (e.g. "must be <= 1" for a stick
        //  array), or list the accepted types if none has it.
        std::string type_matched_error;
        std::string expected;
        bool valid = false;
        for (const JsonValue& option : any_of->to_array_throw()){
            std::string error = validate_json_schema(option, value, path);
            if (error.empty()){
                valid = true;
                break;
            }
            const std::string* option_type = nullptr;
            if (option.is_object()){
                const JsonObject* option_obj = option.to_object();
                if (option_obj != nullptr){
                    option_type = option_obj->get_string("type");
                }
            }
            if (option_type != nullptr){
                expected += (expected.empty() ? "" : " or ") + *option_type;
                if (type_matched_error.empty() && matches_type(*option_type, value)){
                    type_matched_error = error;
                }
            }
        }
        if (!valid){
            return type_matched_error.empty()
                ? where(path) + " must be " + with_article(expected) + ", not " + json_type_name(value)
                : type_matched_error;
        }
    }

    const std::string* type = sch.get_string("type");
    if (type != nullptr && !matches_type(*type, value)){
        return where(path) + " must be " + with_article(*type) + ", not " + json_type_name(value);
    }

    const JsonValue* enum_values = sch.get_value("enum");
    if (enum_values != nullptr && enum_values->is_array()){
        bool found = false;
        for (const JsonValue& allowed : enum_values->to_array_throw()){
            found |= allowed == value;
        }
        if (!found){
            return where(path) + " must be one of " + enum_values->dump(-1);
        }
    }

    if (value.is_float()){
        double x = value.to_double_throw();
        double minimum = 0.0, maximum = 0.0;
        bool has_min = sch.read_float(minimum, "minimum");
        bool has_max = sch.read_float(maximum, "maximum");
        if (has_min && x < minimum){
            return where(path) + " must be >= " + number_text(minimum);
        }
        if (has_max && x > maximum){
            return where(path) + " must be <= " + number_text(maximum);
        }
    }

    if (value.is_array()){
        const JsonArray& items = value.to_array_throw();
        int64_t min_items = 0, max_items = 0;
        bool has_min_items = sch.read_integer(min_items, "minItems");
        bool has_max_items = sch.read_integer(max_items, "maxItems");
        if (has_min_items && items.size() < (size_t)min_items){
            return where(path) + " must have at least " + std::to_string(min_items) + " item(s)";
        }
        if (has_max_items && items.size() > (size_t)max_items){
            return where(path) + " must have at most " + std::to_string(max_items) + " item(s)";
        }
        const JsonValue* item_schema = sch.get_value("items");
        if (item_schema != nullptr){
            for (size_t c = 0; c < items.size(); c++){
                std::string error = validate_json_schema(*item_schema, items[c], path + "[" + std::to_string(c) + "]");
                if (!error.empty()){
                    return error;
                }
            }
        }
    }

    if (value.is_object()){
        const JsonObject& obj = value.to_object_throw();
        const JsonValue* required = sch.get_value("required");
        if (required != nullptr && required->is_array()){
            for (const JsonValue& name : required->to_array_throw()){
                if (!name.is_string()){
                    continue;
                }
                if (obj.find(name.to_string_throw()) == obj.end()){
                    return where(path) + " is missing required property \"" + name.to_string_throw() + "\"";
                }
            }
        }
        const JsonValue* additional = sch.get_value("additionalProperties");
        bool allow_additional = additional == nullptr || !additional->is_boolean() || additional->to_boolean_throw();
        const JsonObject* properties = sch.get_object("properties");
        for (const auto& [key, child] : obj){
            std::string child_path = path.empty() ? key : path + "." + key;
            const JsonValue* child_schema = nullptr;
            if (properties != nullptr){
                child_schema = (*properties).get_value(key);
            }
            if (child_schema != nullptr){
                std::string error = validate_json_schema(*child_schema, child, child_path);
                if (!error.empty()){
                    return error;
                }
            }else if (!allow_additional){
                return "unknown argument \"" + child_path + "\"";
            }
        }
    }
    return "";
}


}


void ToolRegistry::add_tool(
    std::string name,
    std::string description,
    JsonValue input_schema,
    std::function<McpToolResult(const JsonValue&)> handler
){
    if (handler == nullptr){
        throw std::runtime_error("The tool \"" + name + "\" has no handler.");
    }
    add_tool(
        std::move(name), std::move(description), std::move(input_schema),
        [handler = std::move(handler)](const JsonValue& arguments, const ToolCallContext&){
            return handler(arguments);
        }
    );
}
void ToolRegistry::add_tool(
    std::string name,
    std::string description,
    JsonValue input_schema,
    std::function<McpToolResult(const JsonValue&, const ToolCallContext&)> handler
){
    auto tool = std::make_shared<McpTool>();
    tool->name = std::move(name);
    tool->description = std::move(description);
    tool->input_schema = std::move(input_schema);
    tool->handler = std::move(handler);

    std::lock_guard<Mutex> lg(m_lock);
    if (m_index.find(tool->name) != m_index.end()){
        throw std::runtime_error("Tool already registered: " + tool->name);
    }
    m_index[tool->name] = m_tools.size();
    m_tools.emplace_back(std::move(tool));
}

void ToolRegistry::clear(){
    std::lock_guard<Mutex> lg(m_lock);
    m_tools.clear();
    m_index.clear();
}

std::shared_ptr<const McpTool> ToolRegistry::find(const std::string& name) const{
    std::lock_guard<Mutex> lg(m_lock);
    auto iter = m_index.find(name);
    return iter == m_index.end() ? nullptr : m_tools[iter->second];
}

size_t ToolRegistry::size() const{
    std::lock_guard<Mutex> lg(m_lock);
    return m_tools.size();
}

JsonValue ToolRegistry::tools_list() const{
    std::lock_guard<Mutex> lg(m_lock);
    JsonArray ret;
    for (const std::shared_ptr<const McpTool>& tool : m_tools){
        JsonObject entry_json;
        entry_json["name"] = JsonValue(tool->name);
        entry_json["description"] = JsonValue(tool->description);
        entry_json["inputSchema"] = tool->input_schema.clone();
        ret.push_back(JsonValue(std::move(entry_json)));
    }
    return JsonValue(std::move(ret));
}

std::string ToolRegistry::validate_arguments(const McpTool& tool, const JsonValue& arguments){
    return validate_json_schema(tool.input_schema, arguments, "");
}

JsonValue ToolRegistry::with_defaults(const McpTool& tool, const JsonValue& arguments){
    //  "arguments" is a validated tool call, so it is an object; the
    //  empty object is a defensive fallback only.
    JsonValue ret = arguments.is_object()
        ? arguments.clone()
        : JsonValue(JsonObject());
    const JsonObject* schema = tool.input_schema.is_object() ? tool.input_schema.to_object() : nullptr;
    const JsonObject* properties = schema != nullptr ? schema->get_object("properties") : nullptr;
    if (properties == nullptr){
        return ret;
    }
    JsonObject& out = ret.to_object_throw();
    for (const auto& [key, property] : *properties){
        if (out.find(key) != out.end()){
            continue;
        }
        const JsonValue* default_value = nullptr;
        if (property.is_object()){
            const JsonObject* property_obj = property.to_object();
            if (property_obj != nullptr){
                default_value = property_obj->get_value("default");
            }
        }
        if (default_value != nullptr){
            out[key] = default_value->clone();
        }
    }
    return ret;
}


}
}
