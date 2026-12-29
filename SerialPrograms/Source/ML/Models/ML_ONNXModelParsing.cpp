/*  ML ONNX Model Parsing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <optional>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "ML_ONNXFieldNumbers.h"
#include "ML_ONNXProtoField.h"
#include "ML_ONNXModelParsing.h"

namespace PokemonAutomation{
namespace ML{


namespace{

//  Return the byte range of `model_part` in `model_bytes`.
//  `model_part` must be a view into `model_bytes`.
OnnxByteRange get_byte_range_in_model(
    std::string_view model_bytes,
    std::string_view model_part
){
    return OnnxByteRange{
        .offset = (size_t)(model_part.data() - model_bytes.data()),
        .size = model_part.size(),
    };
}


//  Given a model graph node field `node_field` read from `model_bytes`, return the
//  node's fields and where the node is in `model_bytes`.
OnnxGraphNode read_graph_node(
    std::string_view model_bytes,
    const ProtoField& node_field
){
    OnnxGraphNode node;
    node.byte_range = get_byte_range_in_model(model_bytes, node_field.encoded);
    ProtoReader reader(node_field.payload);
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
                node.float_attributes[std::string(attr_name)] = *attr_value;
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
        //  Parsing `VALUE_INFO_TYPE`:
        //  ValueInfoProto.type -> TypeProto.tensor_type -> TypeProto.Tensor.shape -> dims
        expect_wire_type(field, WireType::LENGTH_DELIMITED, "ValueInfoProto.type");
        ProtoReader type_reader(field.payload);
        ProtoField type_field;
        while (type_reader.next(type_field)){
            if (type_field.number != TYPE_TENSOR){
                continue;
            }
            //  Parse `TYPE_TENSOR`:
            expect_wire_type(type_field, WireType::LENGTH_DELIMITED, "TypeProto.tensor_type");
            ProtoReader tensor_reader(type_field.payload);
            ProtoField tensor_field;
            while (tensor_reader.next(tensor_field)){
                if (tensor_field.number != TENSOR_TYPE_SHAPE){
                    continue;
                }
                //  Parse `TENSOR_TYPE_SHAPE`:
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

//  Given raw bytes of one operator set the model imports (a `MODEL_OPSET_IMPORT`
//  field), return its version if it is the default ONNX operator set. Return
//  `std::nullopt` otherwise.
std::optional<int64_t> read_default_opset_version(std::string_view opset_bytes){
    std::string_view opset_domain;
    int64_t opset_version = 0;
    ProtoReader opset_reader(opset_bytes);
    ProtoField opset_field;
    while (opset_reader.next(opset_field)){
        if (opset_field.number == OPSET_DOMAIN){
            expect_wire_type(
                opset_field, WireType::LENGTH_DELIMITED, "OperatorSetIdProto.domain"
            );
            opset_domain = opset_field.payload;
        }else if (opset_field.number == OPSET_VERSION){
            expect_wire_type(opset_field, WireType::VARINT, "OperatorSetIdProto.version");
            opset_version = (int64_t)opset_field.varint;
        }
    }
    if (!is_default_domain(opset_domain)){
        return std::nullopt;
    }
    return opset_version;
}

//  Given the model graph field `graph_field` read from `model_bytes`, return the
//  model graph: its nodes, weight tensor names, input and output tensors, and where
//  the graph and its nodes are in `model_bytes`.
OnnxModelGraph read_model_graph(
    std::string_view model_bytes,
    const ProtoField& graph_field
){
    OnnxModelGraph model_graph;
    model_graph.byte_range = get_byte_range_in_model(model_bytes, graph_field.encoded);
    model_graph.content_byte_range =
        get_byte_range_in_model(model_bytes, graph_field.payload);

    std::vector<OnnxModelIOTensor> graph_input_tensors;
    ProtoReader reader(graph_field.payload);
    ProtoField field;
    while (reader.next(field)){
        switch (field.number){
        case GRAPH_NODE:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.node");
            model_graph.nodes.emplace_back(read_graph_node(model_bytes, field));
            break;
        case GRAPH_INITIALIZER:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.initializer");
            model_graph.weight_tensor_names.emplace(read_tensor_name(field.payload));
            break;
        case GRAPH_INPUT:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.input");
            graph_input_tensors.emplace_back(read_io_tensor_info(field.payload));
            break;
        case GRAPH_OUTPUT:
            expect_wire_type(field, WireType::LENGTH_DELIMITED, "GraphProto.output");
            model_graph.output_names.emplace_back(
                read_io_tensor_info(field.payload).name
            );
            break;
        default:;
        }
    }
    for (OnnxModelIOTensor& input_tensor : graph_input_tensors){
        //  If a graph input tensor is not a weight tensor, then it is a
        //  model input tensor.
        //  Old ONNX model may treat a weight tensor as part of the model
        //  graph input as well.
        if (!model_graph.weight_tensor_names.contains(input_tensor.name)){
            model_graph.input_tensors.emplace_back(std::move(input_tensor));
        }
    }
    return model_graph;
}


}   //  anonymous namespace


bool is_default_domain(std::string_view domain){
    return domain.empty() || domain == "ai.onnx";
}

OnnxModelInfo read_onnx_model_info(std::string_view model_bytes){
    OnnxModelInfo model_info;
    bool has_graph = false;
    ProtoReader model_reader(model_bytes);
    ProtoField model_field;
    while (model_reader.next(model_field)){
        if (model_field.number == MODEL_GRAPH){
            expect_wire_type(model_field, WireType::LENGTH_DELIMITED, "ModelProto.graph");
            //  Protobuf would merge two graph fields into one graph. ONNX files never
            //  have two, so don't handle it.
            if (has_graph){
                throw ParseException("ONNX: the model has more than one graph.");
            }
            has_graph = true;
            model_info.graph = read_model_graph(model_bytes, model_field);
        }else if (model_field.number == MODEL_OPSET_IMPORT){
            expect_wire_type(
                model_field, WireType::LENGTH_DELIMITED, "ModelProto.opset_import"
            );
            const std::optional<int64_t> opset_version =
                read_default_opset_version(model_field.payload);
            if (opset_version){
                model_info.opset_version = *opset_version;
            }
        }
    }
    if (!has_graph){
        throw ParseException("ONNX: the model has no graph.");
    }
    return model_info;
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

//  Return whether `byte_range` of `model` holds exactly one protobuf field, with field
//  number `field_number`.
bool holds_one_field(
    std::string_view model,
    const OnnxByteRange& byte_range,
    uint32_t field_number
){
    if (byte_range.offset + byte_range.size > model.size()){
        return false;
    }
    const std::string_view bytes = model.substr(byte_range.offset, byte_range.size);
    ProtoReader reader(bytes);
    ProtoField field;
    return reader.next(field) && field.number == field_number && field.encoded == bytes;
}

}   //  anonymous namespace


std::string make_test_onnx_model(){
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


namespace{

//  `read_onnx_model_info()` reads the nodes, opset, inputs and outputs, and where the
//  graph and its nodes are.
class Test_ONNXModelParsing_ReadInfo : public UnitTest{
public:
    Test_ONNXModelParsing_ReadInfo()
        : UnitTest("ML::ONNXModelParsing::ReadInfo")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string model = make_test_onnx_model();
        const OnnxModelInfo model_info = read_onnx_model_info(model);
        if (model_info.opset_version != 14){
            return "Wrong opset version: " + std::to_string(model_info.opset_version);
        }

        const OnnxModelGraph& model_graph = model_info.graph;
        const std::vector<OnnxGraphNode>& graph_nodes = model_graph.nodes;
        if (graph_nodes.size() != 2){
            return "Wrong number of nodes: " + std::to_string(graph_nodes.size());
        }
        //  The tensors of the test model: x -> HardSwish -> h -> HardSigmoid -> y.
        //  Each node has one of these lists as its input or output names.
        const std::vector<std::string> X_NAMES = {"x"};
        const std::vector<std::string> H_NAMES = {"h"};
        const std::vector<std::string> Y_NAMES = {"y"};
        const OnnxGraphNode& swish_node = graph_nodes[0];
        if (swish_node.op_type != "HardSwish" || swish_node.name != "swish" ||
            swish_node.inputs != X_NAMES || swish_node.outputs != H_NAMES ||
            !swish_node.float_attributes.empty()
        ){
            return "Wrong HardSwish node.";
        }
        const OnnxGraphNode& sigmoid_node = graph_nodes[1];
        const std::map<std::string, float> SIGMOID_ATTRIBUTES = {
            {"alpha", 0.3f},
            {"beta", 0.4f},
        };
        if (sigmoid_node.op_type != "HardSigmoid" || sigmoid_node.name != "sigmoid" ||
            sigmoid_node.inputs != H_NAMES || sigmoid_node.outputs != Y_NAMES ||
            sigmoid_node.float_attributes != SIGMOID_ATTRIBUTES
        ){
            return "Wrong HardSigmoid node.";
        }

        //  The graph content ends where the whole graph field ends.
        const OnnxByteRange& graph_byte_range = model_graph.byte_range;
        const OnnxByteRange& graph_content_byte_range = model_graph.content_byte_range;
        if (!holds_one_field(model, graph_byte_range, MODEL_GRAPH) ||
            graph_content_byte_range.offset + graph_content_byte_range.size !=
                graph_byte_range.offset + graph_byte_range.size
        ){
            return "Wrong graph byte range.";
        }
        for (const OnnxGraphNode& node : graph_nodes){
            if (!holds_one_field(model, node.byte_range, GRAPH_NODE)){
                return "Wrong byte range of node " + node.name + ".";
            }
        }
        if (!model_graph.weight_tensor_names.empty()){
            return "Wrong weight tensor names.";
        }
        if (model_graph.output_names != std::vector<std::string>{"y"}){
            return "Wrong outputs.";
        }
        const std::vector<OnnxModelIOTensor>& input_tensors = model_graph.input_tensors;
        if (input_tensors.size() != 1 || input_tensors[0].name != "x" ||
            input_tensors[0].shape.size() != 2
        ){
            return "Wrong inputs.";
        }
        const std::vector<OnnxDimension>& shape = input_tensors[0].shape;
        if (shape[0].size != 1 || !shape[0].name.empty() || shape[1].size != -1 || shape[1].name != "width"){
            return "Wrong input shape.";
        }

        //  Cut-off data is rejected.
        try{
            read_onnx_model_info(std::string_view(model).substr(0, model.size() - 3));
            return "Cut-off model data did not throw.";
        }catch (const ParseException&){}
        return true;
    }
};

}   //  anonymous namespace


void add_tests_ONNXModelParsing(UnitTestDatabase& database){
    database.add<Test_ONNXModelParsing_ReadInfo>();
}


}
}
