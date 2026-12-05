/*  ML ONNX Model Editing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <unordered_set>
#include <vector>
#include <onnxruntime_cxx_api.h>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Strings/UniqueNames.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "ML_OrtEnv.h"
#include "ML_ONNXModelEditing.h"

namespace PokemonAutomation{
namespace ML{


namespace{

//  Protobuf wire format
//
//  A protobuf message is a list of (potentially nested) fields.
//  Each field starts with a varint "tag": (field number << 3) | wire type.
//  The wire type says how the value is stored:
//  - VARINT: a variable-length integer, 7 bits per byte, low bits first. The top
//    bit of each byte says whether another byte follows. The "tag" itself is a
//    varint.
//  - FIXED64 / FIXED32: 8 / 4 bytes, little-endian (e.g. a float is FIXED32).
//  - LENGTH_DELIMITED: a varint byte count, then that many bytes. Strings, bytes,
//    embedded messages and packed repeated numbers use this.
enum class WireType : uint8_t{
    VARINT = 0,
    FIXED64 = 1,
    LENGTH_DELIMITED = 2,
    FIXED32 = 5,
};

//  One field of a protobuf message, as read by `ProtoReader`.
//  Each field starts with a varint "tag": (field number << 3) | wire type.
//  It is then followed with the real data stored, which can have four types.
//  See comments of `WireType` for details.
struct ProtoField{
    uint32_t number = 0;
    WireType type = WireType::VARINT;
    //  The value of a `VARINT` field.
    uint64_t varint = 0;
    //  The raw bytes of a `FIXED32` / `FIXED64` field or the content of a
    //  `LENGTH_DELIMITED` field (without its length).
    std::string_view payload;
    //  The whole field as stored, tag included. Append it to an output
    //  message to copy the field unchanged.
    std::string_view encoded;
};


//  ONNX message field numbers, from onnx.proto (v1.18.0):
//  https://github.com/onnx/onnx/blob/v1.18.0/onnx/onnx.proto
//
//  The ONNX file is a hierarchy of ProtoFields:
//  - ModelProto, aka the entire model, made by two fields:
//    - MODEL_OPSET_IMPORT, OperatorSetIdProto, made by two fields:
//      - OPSET_DOMAIN
//      - OPSET_VERSION
//    - MODEL_GRAPH, GraphProto, a model graph made by four fields:
//      - GRAPH_NODE, NodeProto, a node in the model graph
//        - NODE_INPUT
//        - NODE_OUTPUT
//        - NODE_NAME
//        - NODE_OP_TYPE
//        - NODE_ATTRIBUTE
//        - NODE_DOMAIN
//      - GRAPH_INITIALIZER, a stored tensor (aka weights)
//        - TENSOR_DATA_TYPE
//        - TENSOR_NAME
//        - TENSOR_RAW_DATA
//      - GRAPH_INPUT, a graph input tensor
//        - VALUE_INFO_NAME, tensor name
//        - VALUE_INFO_TYPE
//          - TYPE_TENSOR
//            - TENSOR_TYPE_SHAPE
//              - SHAPE_DIM, a tensor dim
//                - DIM_PARAM, dim name
//                - DIM_VALUE, dim value
//      - GRAPH_OUTPUT
//        - VALUE_INFO_NAME
//        - VALUE_INFO_TYPE
//          - TYPE_TENSOR
//            - TENSOR_...

//  ModelProto
constexpr uint32_t MODEL_GRAPH          = 7;
constexpr uint32_t MODEL_OPSET_IMPORT   = 8;
//  OperatorSetIdProto
constexpr uint32_t OPSET_DOMAIN         = 1;
constexpr uint32_t OPSET_VERSION        = 2;
//  GraphProto
constexpr uint32_t GRAPH_NODE           = 1;
constexpr uint32_t GRAPH_INITIALIZER    = 5;
constexpr uint32_t GRAPH_INPUT          = 11;
constexpr uint32_t GRAPH_OUTPUT         = 12;
//  NodeProto
constexpr uint32_t NODE_INPUT           = 1;
constexpr uint32_t NODE_OUTPUT          = 2;
constexpr uint32_t NODE_NAME            = 3;
constexpr uint32_t NODE_OP_TYPE         = 4;
constexpr uint32_t NODE_ATTRIBUTE       = 5;
constexpr uint32_t NODE_DOMAIN          = 7;
//  AttributeProto
constexpr uint32_t ATTRIBUTE_NAME       = 1;
constexpr uint32_t ATTRIBUTE_FLOAT      = 2;
//  ValueInfoProto
constexpr uint32_t VALUE_INFO_NAME      = 1;
constexpr uint32_t VALUE_INFO_TYPE      = 2;
//  TypeProto
constexpr uint32_t TYPE_TENSOR          = 1;
//  TypeProto.Tensor
constexpr uint32_t TENSOR_TYPE_SHAPE    = 2;
//  TensorShapeProto
constexpr uint32_t SHAPE_DIM            = 1;
//  TensorShapeProto.Dimension
constexpr uint32_t DIM_VALUE            = 1;
constexpr uint32_t DIM_PARAM            = 2;
//  TensorProto
constexpr uint32_t TENSOR_DATA_TYPE     = 2;
constexpr uint32_t TENSOR_NAME          = 8;
constexpr uint32_t TENSOR_RAW_DATA      = 9;
//  TensorProto.DataType
constexpr uint64_t DATA_TYPE_FLOAT      = 1;


//  The fields of a NodeProto (aka a model graph node)
struct NodeFields{
    //  Node input names
    std::vector<std::string_view> inputs;
    //  Node output names
    std::vector<std::string_view> outputs;
    //  Node name
    std::string_view name;
    //  Node op type
    std::string_view op_type;
    //  Node domain
    std::string_view domain;
    //  Node float attributes, e.g. {"alpha", 0.2f}.
    std::map<std::string_view, float> attributes;
};


//  Read the fields of one protobuf message in order.
//  It does not copy any data: `ProtoField` points into the data given to the constructor.
class ProtoReader{
public:
    explicit ProtoReader(std::string_view data)
        : m_data(data)
    {}

    //  Read the next field into `field`. Return false at the end of the message.
    //  Throws `ParseException` if the data is cut off or malformed.
    bool next(ProtoField& field){
        if (m_pos >= m_data.size()){
            return false;
        }
        const size_t start = m_pos;
        const uint64_t tag = read_varint();
        field.number = (uint32_t)(tag >> 3);
        if (field.number == 0 || (tag >> 3) > UINT32_MAX){
            throw ParseException("Protobuf: invalid field number.");
        }
        field.varint = 0;
        field.payload = {};
        const uint8_t wire_type = uint8_t(tag & 0b111);
        switch (wire_type){
        case (uint8_t)WireType::VARINT:
            field.type = WireType::VARINT;
            field.varint = read_varint();
            break;
        case (uint8_t)WireType::FIXED64:
            field.type = WireType::FIXED64;
            field.payload = read_bytes(8);
            break;
        case (uint8_t)WireType::LENGTH_DELIMITED:
            field.type = WireType::LENGTH_DELIMITED;
            field.payload = read_bytes(read_varint());
            break;
        case (uint8_t)WireType::FIXED32:
            field.type = WireType::FIXED32;
            field.payload = read_bytes(4);
            break;
        default:
            //  3 and 4 are the deprecated "groups", which ONNX does not use.
            throw ParseException("Protobuf: unsupported wire type " +
                std::to_string(wire_type) + ".");
        }
        field.encoded = m_data.substr(start, m_pos - start);
        return true;
    }

private:
    //  Read one varint integer, aka a variable-length integer.
    //  It is 7 bits per byte, low bits first. The top bit of each byte says
    //  whether another byte follows.
    uint64_t read_varint(){
        uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 7){
            if (m_pos >= m_data.size()){
                throw ParseException("Protobuf: data ends inside a varint.");
            }
            const uint8_t byte = (uint8_t)m_data[m_pos++];
            value |= (uint64_t)(byte & 0x7f) << shift;
            if ((byte & 0x80) == 0){
                return value;
            }
        }
        throw ParseException("Protobuf: varint is longer than 10 bytes.");
    }

    // read the next `bytes` bytes as a `string_view`
    std::string_view read_bytes(uint64_t bytes){
        if (bytes > m_data.size() - m_pos){
            throw ParseException("Protobuf: field is longer than the data left.");
        }
        std::string_view ret = m_data.substr(m_pos, (size_t)bytes);
        m_pos += (size_t)bytes;
        return ret;
    }

    std::string_view m_data;
    size_t m_pos = 0;
};

//  Throw `ParseException` if the wire type in `field` does not match `type`
void expect_wire_type(const ProtoField& field, WireType type, const char* what){
    if (field.type != type){
        throw ParseException(std::format("ONNX: wrong protobuf wire type for {}.", what));
    }
}

//  Read the float from a `FIXED32` field
float read_float(const ProtoField& field){
    expect_wire_type(field, WireType::FIXED32, "a float");
    uint32_t bits = 0;
    for (int c = 0; c < 4; c++){
        // Need to convert char into uint8_t first because char can be
        // signed. If it's a negative char, when turned into uint32_t
        // its top bits would all be 1s and become a very large uint32_t
        // value.
        bits |= (uint32_t)(uint8_t)field.payload[c] << (8 * c);
    }
    return std::bit_cast<float>(bits);
}

//  Append an unsigned integer as a varint to the end of `out`.
void write_varint(std::string& out, uint64_t value){
    while (value >= 0x80){
        out += (char)((value & 0x7f) | 0x80);
        value >>= 7;
    }
    out += (char)value;
}

//  Append a `ProtoField` tag to the end of `out`.
void write_tag(std::string& out, uint32_t field_number, WireType type){
    write_varint(out, ((uint64_t)field_number << 3) | (uint8_t)type);
}
//  Append a VARINT `ProtoField`.
void write_varint_field(std::string& out, uint32_t field_number, uint64_t value){
    write_tag(out, field_number, WireType::VARINT);
    write_varint(out, value);
}

//  Append a LENGTH_DELIMITED `ProtoField`.
void write_bytes_field(std::string& out, uint32_t field_number, std::string_view bytes){
    write_tag(out, field_number, WireType::LENGTH_DELIMITED);
    write_varint(out, bytes.size());
    out += bytes;
}

//  Append a FIXED32 `ProtoField`.
void write_float_field(std::string& out, uint32_t field_number, float value){
    write_tag(out, field_number, WireType::FIXED32);
    uint32_t bits = std::bit_cast<uint32_t>(value);
    for (int c = 0; c < 4; c++){
        out += (char)(bits & 0xff);
        bits >>= 8;
    }
}

//  Whether `domain` is the default ONNX operator domain. Both spellings are allowed.
bool is_default_domain(std::string_view domain){
    return domain.empty() || domain == "ai.onnx";
}


//  Given raw bytes of a model graph node, return its fields
NodeFields read_graph_node(std::string_view node_bytes){
    NodeFields node;
    ProtoReader reader(node_bytes);
    ProtoField field;
    while (reader.next(field)){
        switch (field.number){
        case NODE_INPUT:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "NodeProto.input");
            node.inputs.emplace_back(field.payload);
            break;
        case NODE_OUTPUT:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "NodeProto.output");
            node.outputs.emplace_back(field.payload);
            break;
        case NODE_NAME:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "NodeProto.name");
            node.name = field.payload;
            break;
        case NODE_OP_TYPE:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "NodeProto.op_type");
            node.op_type = field.payload;
            break;
        case NODE_DOMAIN:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "NodeProto.domain");
            node.domain = field.payload;
            break;
        case NODE_ATTRIBUTE:{
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "NodeProto.attribute");
            std::string_view attr_name;
            std::optional<float> attr_value;
            ProtoReader attribute_reader(field.payload);
            ProtoField attribute_field;
            while (attribute_reader.next(attribute_field)){
                if (attribute_field.number == ATTRIBUTE_NAME){
                    expect_wire_type(attribute_field, WireType::LENGTH_DELIMITED, "AttributeProto.name");
                    attr_name = attribute_field.payload;
                }else if (attribute_field.number == ATTRIBUTE_FLOAT){
                    attr_value = read_float(attribute_field);
                }
            }
            if (attr_value){
                node.attributes[attr_name] = *attr_value;
            }
            break;
        }
        default:;
        }
    }
    return node;
}

//  Given raw bytes of a model graph input or output field info,
//  read its tensor name and tensor shape.
//  The input is called `value_info_bytes` since the proto format of
//  a graph input or output field is called ValueInfoProto.
OnnxModelIOTensor read_io_tensor_info(std::string_view value_info_bytes){
    OnnxModelIOTensor ret;
    ProtoReader reader(value_info_bytes);
    ProtoField field;
    while (reader.next(field)){
        if (field.number == VALUE_INFO_NAME){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "ValueInfoProto.name");
            ret.name = field.payload;
            continue;
        }
        if (field.number != VALUE_INFO_TYPE){
            continue;
        }
        // Parsing `VALUE_INFO_TYPE`:
        //  ValueInfoProto.type -> TypeProto.tensor_type -> TypeProto.Tensor.shape -> dims
        expect_wire_type(field, WireType::LENGTH_DELIMITED, "ValueInfoProto.type");
        ProtoReader type_reader(field.payload);
        ProtoField type_field;
        while (type_reader.next(type_field)){
            if (type_field.number != TYPE_TENSOR){
                continue;
            }
            // Parse `TYPE_TENSOR`:
            expect_wire_type(type_field, WireType::LENGTH_DELIMITED, "TypeProto.tensor_type");
            ProtoReader tensor_reader(type_field.payload);
            ProtoField tensor_field;
            while (tensor_reader.next(tensor_field)){
                if (tensor_field.number != TENSOR_TYPE_SHAPE){
                    continue;
                }
                // Parse `TENSOR_TYPE_SHAPE`:
                expect_wire_type(tensor_field, WireType::LENGTH_DELIMITED, "TypeProto.Tensor.shape");
                ret.shape.clear();
                ProtoReader shape_reader(tensor_field.payload);
                ProtoField dim_field;
                while (shape_reader.next(dim_field)){
                    if (dim_field.number != SHAPE_DIM){
                        continue;
                    }
                    expect_wire_type(dim_field, WireType::LENGTH_DELIMITED, "TensorShapeProto.dim");
                    OnnxDimension dim;
                    ProtoReader dimension_reader(dim_field.payload);
                    ProtoField dim_value_field;
                    while (dimension_reader.next(dim_value_field)){
                        if (dim_value_field.number == DIM_VALUE){
                            expect_wire_type(dim_value_field, WireType::VARINT, "Dimension.dim_value");
                            dim.size = (int64_t)dim_value_field.varint;
                        }else if (dim_value_field.number == DIM_PARAM){
                            expect_wire_type(dim_value_field, WireType::LENGTH_DELIMITED, "Dimension.dim_param");
                            dim.name = dim_value_field.payload;
                        }
                    }
                    ret.shape.emplace_back(std::move(dim));
                }
            }
        }
    }
    return ret;
}

//  Given raw bytes of a tensor field, read only its name.
std::string_view read_tensor_name(std::string_view tensor_bytes){
    std::string_view name;
    ProtoReader reader(tensor_bytes);
    ProtoField field;
    while (reader.next(field)){
        if (field.number == TENSOR_NAME){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "TensorProto.name");
            name = field.payload;
        }
    }
    return name;
}

//  Given raw ONNX model file bytes, return the string view for its model graph field.
//  Also set `opset_version` to the version of the default ONNX operator set the model
//  uses (0 if none).
std::string_view read_model_graph_and_opset(std::string_view model_bytes, int64_t& opset_version){
    std::string_view graph;
    opset_version = 0;
    ProtoReader reader(model_bytes);
    ProtoField field;
    while (reader.next(field)){
        if (field.number == MODEL_GRAPH){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "ModelProto.graph");
            graph = field.payload;
        }else if (field.number == MODEL_OPSET_IMPORT){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "ModelProto.opset_import");
            std::string_view domain;
            int64_t version = 0;
            ProtoReader opset(field.payload);
            ProtoField opset_field;
            while (opset.next(opset_field)){
                if (opset_field.number == OPSET_DOMAIN){
                    expect_wire_type(opset_field, WireType::LENGTH_DELIMITED, "OperatorSetIdProto.domain");
                    domain = opset_field.payload;
                }else if (opset_field.number == OPSET_VERSION){
                    expect_wire_type(opset_field, WireType::VARINT, "OperatorSetIdProto.version");
                    version = (int64_t)opset_field.varint;
                }
            }
            if (is_default_domain(domain)){
                opset_version = version;
            }
        }
    }
    if (graph.empty()){
        throw ParseException("ONNX: the model has no graph.");
    }
    return graph;
}


//  Define and host new constant values (alpha and beta values) used in the new ops
//  in the model graph.
class FloatConstants{
public:
    explicit FloatConstants(UniqueNames& names)
        : m_names(names)
    {}
    //  Return the name of the constant with value `value`, creating it on first use.
    const std::string& get(float value){
        const uint32_t bits = std::bit_cast<uint32_t>(value);
        auto iter = m_constants.find(bits);
        if (iter != m_constants.end()){
            return iter->second;
        }
        // "pa" short for "Pokemon Automation"
        const std::string name = m_names.make(
            "pa_hard_activation_constant_" + std::to_string(m_constants.size()));
        return m_constants.emplace(bits, name).first->second;
    }
    //  Append every constant to the GraphProto `graph` as a scalar float tensor.
    void write_new_constants(std::string& graph) const{
        for (const auto& item : m_constants){
            std::string tensor_field;
            write_varint_field(tensor_field, TENSOR_DATA_TYPE, DATA_TYPE_FLOAT);
            write_bytes_field(tensor_field, TENSOR_NAME, item.second);
            //  raw_data is the value in little-endian byte order.
            std::string raw_data;
            uint32_t bits = item.first;
            for (int c = 0; c < 4; c++){
                raw_data += (char)(bits & 0xff);
                bits >>= 8;
            }
            write_bytes_field(tensor_field, TENSOR_RAW_DATA, raw_data);
            write_bytes_field(graph, GRAPH_INITIALIZER, tensor_field);
        }
    }
private:
    UniqueNames& m_names;
    //  Constant bitset -> constant name.
    //  Didn't use float as key for the rare (broken) case that the float is NaN.
    std::map<uint32_t, std::string> m_constants;
};

//  Append a NodeProto field with a default-domain operator to the GraphProto `graph`.
void write_node(
    std::string& graph,
    std::string_view node_op_type,
    std::initializer_list<std::string_view> node_inputs,
    std::string_view node_output,
    std::string_view node_name
){
    std::string node;
    for (std::string_view input : node_inputs){
        write_bytes_field(node, NODE_INPUT, input);
    }
    write_bytes_field(node, NODE_OUTPUT, node_output);
    write_bytes_field(node, NODE_NAME, node_name);
    write_bytes_field(node, NODE_OP_TYPE, node_op_type);
    write_bytes_field(graph, GRAPH_NODE, node);
}

//  Append the nodes that compute HardSigmoid(input) = Clip(alpha * input + beta, 0, 1)
//  into `graph`. `prefix` is the base for the names of the new nodes and tensors.
void write_hard_sigmoid(
    std::string& graph, UniqueNames& unique_names, FloatConstants& constants,
    std::string_view node_input, std::string_view output, const std::string& prefix,
    float alpha, float beta
){
    // "pa" short for "Pokemon Automation"
    const std::string scaled = unique_names.make(prefix + "_pa_scaled");
    const std::string shifted = unique_names.make(prefix + "_pa_shifted");
    write_node(
        graph, "Mul", {node_input, constants.get(alpha)},
        scaled, unique_names.make(prefix + "_pa_mul")
    );
    write_node(
        graph, "Add", {scaled, constants.get(beta)},
        shifted, unique_names.make(prefix + "_pa_add")
    );
    write_node(
        graph, "Clip", {shifted, constants.get(0.0f), constants.get(1.0f)},
        output, unique_names.make(prefix + "_pa_clip")
    );
}

//  Return a copy of the GraphProto `graph_bytes` with HardSwish and HardSigmoid
//  nodes replaced by the same math written with Mul, Add and Clip:
//    HardSigmoid(x) = Clip(alpha * x + beta, 0, 1)   (alpha = 0.2, beta = 0.5 unless set)
//    HardSwish(x)   = x * Clip(x / 6 + 0.5, 0, 1)
std::string replace_hard_activations_in_graph(std::string_view graph_bytes){
    //  1. Collect every name already in the graph to avoid name clash.
    UniqueNames unique_names;
    ProtoReader reader(graph_bytes);
    ProtoField field;
    while (reader.next(field)){
        if (field.number == GRAPH_NODE){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.node");
            NodeFields node = read_graph_node(field.payload);
            unique_names.register_name(node.name);
            for (std::string_view output : node.outputs){
                unique_names.register_name(output);
            }
        }else if (field.number == GRAPH_INITIALIZER){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.initializer");
            unique_names.register_name(read_tensor_name(field.payload));
        }else if (field.number == GRAPH_INPUT){
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.input");
            unique_names.register_name(read_io_tensor_info(field.payload).name);
        }
    }

    //  2. Copy the graph field by field, writing the replacement nodes in place of
    //     the old ones so that the node order stays topological.
    FloatConstants constants(unique_names);
    std::string graph;
    graph.reserve(graph_bytes.size());
    reader = ProtoReader(graph_bytes);
    while (reader.next(field)){
        if (field.number != GRAPH_NODE){
            graph += field.encoded;
            continue;
        }
        NodeFields node = read_graph_node(field.payload);
        const bool simple_node =
            is_default_domain(node.domain) &&
            node.inputs.size() == 1 && node.outputs.size() == 1 &&
            !node.inputs[0].empty() && !node.outputs[0].empty();
        if (!simple_node || (node.op_type != "HardSwish" && node.op_type != "HardSigmoid")){
            graph += field.encoded;
            continue;
        }

        std::string_view node_input = node.inputs[0];
        std::string_view node_output = node.outputs[0];
        const std::string prefix(node.name.empty() ? node_output : node.name);
        if (node.op_type == "HardSigmoid"){
            auto alpha = node.attributes.find("alpha");
            auto beta = node.attributes.find("beta");
            // Defaults used in ONNX
            const float ALPHA_DEFAULT = 0.2f;
            const float BETA_DEFAULT = 0.5f;
            // HardSigmoid(input) = Clip(alpha * input + beta, 0, 1)
            write_hard_sigmoid(
                graph, unique_names, constants, node_input, node_output, prefix,
                alpha == node.attributes.end() ? ALPHA_DEFAULT : alpha->second,
                beta == node.attributes.end() ? BETA_DEFAULT : beta->second
            );
        }else{
            //  HardSwish(x) = x * HardSigmoid(x) with alpha = 1/6, beta = 0.5.
            const std::string gate = unique_names.make(prefix + "_pa_gate");
            write_hard_sigmoid(graph, unique_names, constants, node_input, gate, prefix, 1.0f / 6, 0.5f);
            write_node(graph, "Mul", {node_input, gate}, node_output, unique_names.make(prefix + "_pa_gate_mul"));
        }
    }

    //  3. Add the constants the new nodes use.
    constants.write_new_constants(graph);
    return graph;
}


}   //  anonymous namespace


OnnxModelInfo read_onnx_model_info(std::string_view model_bytes){
    OnnxModelInfo model_info;
    const std::string_view model_graph_bytes = read_model_graph_and_opset(
        model_bytes, model_info.opset_version);

    std::unordered_set<std::string_view> weight_tensor_names;
    std::vector<OnnxModelIOTensor> graph_input_tensors;
    ProtoReader graph_reader(model_graph_bytes);
    ProtoField graph_field;
    while (graph_reader.next(graph_field)){
        switch (graph_field.number){
        case GRAPH_NODE:
            expect_wire_type(graph_field, WireType::LENGTH_DELIMITED, "GraphProto.node");
            model_info.graph_node_op_types.emplace(read_graph_node(graph_field.payload).op_type);
            break;
        case GRAPH_INITIALIZER:
            expect_wire_type(graph_field, WireType::LENGTH_DELIMITED, 
                "GraphProto.initializer");
            weight_tensor_names.insert(read_tensor_name(graph_field.payload));
            break;
        case GRAPH_INPUT:
            expect_wire_type(graph_field, WireType::LENGTH_DELIMITED, "GraphProto.input");
            graph_input_tensors.emplace_back(read_io_tensor_info(graph_field.payload));
            break;
        case GRAPH_OUTPUT:
            expect_wire_type(graph_field, WireType::LENGTH_DELIMITED, "GraphProto.output");
            model_info.output_names.emplace_back(read_io_tensor_info(graph_field.payload).name);
            break;
        default:;
        }
    }
    for (OnnxModelIOTensor& input_tensor : graph_input_tensors){
        // If a graph input tensor is not a weight tensor, then it is a
        // model input tensor.
        // Old ONNX model may treat a weight tensor as part of the model
        // graph input as well.
        if (!weight_tensor_names.contains(input_tensor.name)){
            model_info.input_tensors.emplace_back(std::move(input_tensor));
        }
    }
    return model_info;
}


std::string replace_hard_activations(std::string_view model_bytes){
    const OnnxModelInfo model_info = read_onnx_model_info(model_bytes);
    if (!model_info.graph_node_op_types.contains("HardSwish") && 
            !model_info.graph_node_op_types.contains("HardSigmoid")){
        return std::string(model_bytes);
    }
    if (model_info.opset_version < 11){
        //  We need to replace the broken ops using Clip op. But
        //  Clip takes its bounds as inputs only from opset 11.
        return std::string(model_bytes);
    }

    std::string model;
    model.reserve(model_bytes.size() + 4096);
    ProtoReader reader(model_bytes);
    ProtoField field;
    while (reader.next(field)){
        if (field.number == MODEL_GRAPH){
            write_bytes_field(model, MODEL_GRAPH,
                replace_hard_activations_in_graph(field.payload));
        }else{
            model += field.encoded;
        }
    }
    return model;
}


//
//  Unit Tests
//

namespace{

//  Encode a ValueInfoProto for a float tensor. A dimension with size < 0 is dynamic
//  and named `dim.name`.
std::string make_test_value_info(const std::string& name, const std::vector<OnnxDimension>& shape){
    std::string dims;
    for (const OnnxDimension& dim : shape){
        std::string dimension;
        if (dim.size >= 0){
            write_varint_field(dimension, DIM_VALUE, (uint64_t)dim.size);
        }else{
            write_bytes_field(dimension, DIM_PARAM, dim.name);
        }
        write_bytes_field(dims, SHAPE_DIM, dimension);
    }
    std::string tensor_type;
    write_varint_field(tensor_type, 1, DATA_TYPE_FLOAT);    //  TypeProto.Tensor.elem_type
    write_bytes_field(tensor_type, TENSOR_TYPE_SHAPE, dims);
    std::string type;
    write_bytes_field(type, TYPE_TENSOR, tensor_type);
    std::string value_info;
    write_bytes_field(value_info, VALUE_INFO_NAME, name);
    write_bytes_field(value_info, VALUE_INFO_TYPE, type);
    return value_info;
}

//  A model computing y = HardSigmoid(HardSwish(x), alpha = 0.3, beta = 0.4) on an input
//  of shape {1, "width"}, i.e. both operators that `replace_hard_activations()` rewrites.
std::string make_test_model(){
    std::string graph;
    {
        std::string node;
        write_bytes_field(node, NODE_INPUT, "x");
        write_bytes_field(node, NODE_OUTPUT, "h");
        write_bytes_field(node, NODE_NAME, "swish");
        write_bytes_field(node, NODE_OP_TYPE, "HardSwish");
        write_bytes_field(graph, GRAPH_NODE, node);
    }
    {
        std::string node;
        write_bytes_field(node, NODE_INPUT, "h");
        write_bytes_field(node, NODE_OUTPUT, "y");
        write_bytes_field(node, NODE_NAME, "sigmoid");
        write_bytes_field(node, NODE_OP_TYPE, "HardSigmoid");
        for (const auto& [name, value] : {std::pair<const char*, float>{"alpha", 0.3f}, {"beta", 0.4f}}){
            std::string attribute;
            write_bytes_field(attribute, ATTRIBUTE_NAME, name);
            write_float_field(attribute, ATTRIBUTE_FLOAT, value);
            write_varint_field(attribute, 20, 1);   //  AttributeProto.type = FLOAT
            write_bytes_field(node, NODE_ATTRIBUTE, attribute);
        }
        write_bytes_field(graph, GRAPH_NODE, node);
    }
    write_bytes_field(graph, 2, "test");    //  GraphProto.name
    write_bytes_field(graph, GRAPH_INPUT, make_test_value_info("x", {{1, ""}, {-1, "width"}}));
    write_bytes_field(graph, GRAPH_OUTPUT, make_test_value_info("y", {{1, ""}, {-1, "width"}}));

    std::string opset;
    write_bytes_field(opset, OPSET_DOMAIN, "");
    write_varint_field(opset, OPSET_VERSION, 14);

    std::string model;
    write_varint_field(model, 1, 7);    //  ModelProto.ir_version
    write_bytes_field(model, MODEL_OPSET_IMPORT, opset);
    write_bytes_field(model, MODEL_GRAPH, graph);
    return model;
}

//  Run a model from `make_test_model()` on the CPU and return its output.
std::vector<float> run_test_model(const std::string& model, std::vector<float> input){
    Ort::Session session(global_ort_env(), model.data(), model.size(), Ort::SessionOptions());
    const Ort::MemoryInfo memory_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const std::array<int64_t, 2> shape = {1, (int64_t)input.size()};
    Ort::Value tensor = Ort::Value::CreateTensor<float>(
        memory_info, input.data(), input.size(), shape.data(), shape.size()
    );
    const char* input_names[] = {"x"};
    const char* output_names[] = {"y"};
    std::vector<Ort::Value> outputs = session.Run(Ort::RunOptions{nullptr}, input_names, &tensor, 1, output_names, 1);
    const float* data = outputs[0].GetTensorData<float>();
    return std::vector<float>(data, data + input.size());
}


//  `read_onnx_model_info()` reads the operators, opset, inputs and outputs.
class Test_ONNXModelEditing_ReadInfo : public UnitTest{
public:
    Test_ONNXModelEditing_ReadInfo()
        : UnitTest("ML::ONNXModelEditing::ReadInfo")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const OnnxModelInfo model_info = read_onnx_model_info(make_test_model());
        if (model_info.opset_version != 14){
            return "Wrong opset version: " + std::to_string(model_info.opset_version);
        }
        if (model_info.graph_node_op_types != std::unordered_set<std::string>{"HardSigmoid", "HardSwish"}){
            return "Wrong operator types.";
        }
        if (model_info.output_names != std::vector<std::string>{"y"}){
            return "Wrong outputs.";
        }
        if (model_info.input_tensors.size() != 1 || model_info.input_tensors[0].name != "x" || model_info.input_tensors[0].shape.size() != 2){
            return "Wrong inputs.";
        }
        const std::vector<OnnxDimension>& shape = model_info.input_tensors[0].shape;
        if (shape[0].size != 1 || !shape[0].name.empty() || shape[1].size != -1 || shape[1].name != "width"){
            return "Wrong input shape.";
        }

        //  Cut-off data is rejected.
        const std::string model = make_test_model();
        try{
            read_onnx_model_info(std::string_view(model).substr(0, model.size() - 3));
            return "Cut-off model data did not throw.";
        }catch (const ParseException&){}
        return true;
    }
};

//  `replace_hard_activations()` removes both operators and computes the same values.
class Test_ONNXModelEditing_ReplaceHardActivations : public UnitTest{
public:
    Test_ONNXModelEditing_ReplaceHardActivations()
        : UnitTest("ML::ONNXModelEditing::ReplaceHardActivations")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string original = make_test_model();
        const std::string rewritten = replace_hard_activations(original);

        const OnnxModelInfo model_info = read_onnx_model_info(rewritten);
        if (model_info.graph_node_op_types != std::unordered_set<std::string>{"Add", "Clip", "Mul"}){
            std::string types;
            for (const std::string& type : model_info.graph_node_op_types){
                types += type + " ";
            }
            return "Wrong operator types after the rewrite: " + types;
        }
        if (replace_hard_activations(rewritten) != rewritten){
            return "Rewriting a model without the operators changed it.";
        }

        //  Values in every piece of both functions: below -3 (HardSwish is 0), between
        //  -3 and 3 (curved), above 3 (HardSwish is x), and around the HardSigmoid bounds.
        const std::vector<float> input = {-7.0f, -3.0f, -2.5f, -1.0f, -0.1f, 0.0f, 0.4f, 1.0f, 2.9f, 3.0f, 3.5f, 100.0f};
        const std::vector<float> expected = run_test_model(original, input);
        const std::vector<float> actual = run_test_model(rewritten, input);
        for (size_t c = 0; c < input.size(); c++){
            if (std::abs(expected[c] - actual[c]) > 1e-6f){
                return "At x = " + std::to_string(input[c]) + ": original model gives " +
                    std::to_string(expected[c]) + ", rewritten model gives " + std::to_string(actual[c]);
            }
        }
        return true;
    }
};

}   //  anonymous namespace


void add_tests_ONNXModelEditing(UnitTestDatabase& database){
    database.add<Test_ONNXModelEditing_ReadInfo>();
    database.add<Test_ONNXModelEditing_ReplaceHardActivations>();
}



}
}
