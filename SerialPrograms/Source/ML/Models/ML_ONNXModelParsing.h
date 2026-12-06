/*  ML ONNX Model Parsing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Parse ONNX model files directly from their protobuf encoding, without linking the
 *  ONNX or protobuf libraries. The parsed model info can be used to read a model's
 *  input shape or edit the model before creating an ONNX Runtime session with it.
 *
 *  ONNX Runtime has no public API to inspect or change a model before creating
 *  a session. So we parse the ONNX file format (protobuf message, as `ModelProto`
 *  in onnx.proto):
 *  https://protobuf.dev/programming-guides/encoding/
 *  https://github.com/onnx/onnx/blob/v1.18.0/onnx/onnx.proto
 *
 */

#ifndef PokemonAutomation_ML_ONNXModelParsing_H
#define PokemonAutomation_ML_ONNXModelParsing_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace PokemonAutomation{

class UnitTestDatabase;

namespace ML{


//  One dimension of a model input's shape.
struct OnnxDimension{
    //  The fixed size of this dimension, or -1 if the dimension is
    //  dynamic.
    int64_t size = -1;
    //  Optional name of a dynamic dimension, e.g. "DynamicDimension.1".
    //  Fixed dimension have no name.
    std::string name;
};

//  One model input or output tensor: its name and its shape.
struct OnnxModelIOTensor{
    std::string name;
    std::vector<OnnxDimension> shape;
};

//  Where a protobuf field or its content is in the onnx file raw byte
//  stream.
struct OnnxByteRange{
    //  Offset of the first byte in the model bytes.
    size_t offset = 0;
    //  Number of bytes.
    size_t size = 0;
};

//  Content of one model graph node protobuf field (`NodeProto`). Each node
//  runs one operator, e.g. Conv or HardSwish.
struct OnnxGraphNode{
    //  Node name, e.g. "conv_12". It may be empty.
    std::string name;
    //  Operator type, e.g. "Conv", "HardSwish".
    std::string op_type;
    //  Operator domain. Empty or "ai.onnx" for the default ONNX operators.
    std::string domain;
    //  Names of the tensors the node reads. An empty name is an omitted optional input.
    std::vector<std::string> inputs;
    //  Names of the tensors the node writes.
    std::vector<std::string> outputs;
    //  The node's float attributes, e.g. {"alpha", 0.2f}. Attributes of other types are
    //  not read.
    std::map<std::string, float> float_attributes;
    //  Where the whole node is in the model bytes, including its field tag and length.
    //  These bytes also hold the node fields not read above, so copying them copies the
    //  node unchanged.
    OnnxByteRange byte_range;
};

//  Content of the model graph protobuf field (`GraphProto`).
struct OnnxModelGraph{
    //  Where the whole model graph is in the model bytes, including its field tag and
    //  length.
    OnnxByteRange byte_range;
    //  Where the model graph content is in the model bytes: the graph without its
    //  field tag and length.
    OnnxByteRange content_byte_range;
    //  The nodes of the model graph, in the order they are stored.
    //  Subgraphs (the bodies of If/Loop/Scan nodes) are not included.
    std::vector<OnnxGraphNode> nodes;
    //  The names of the weight tensors stored in the model (weight tensors are stored
    //  in "GraphProto.initializer" field).
    std::unordered_set<std::string> weight_tensor_names;
    //  The model input tensors.
    std::vector<OnnxModelIOTensor> input_tensors;
    //  The model output tensor names.
    std::vector<std::string> output_names;
};

//  Overall ONNX model info, read by `read_onnx_model_info()`.
struct OnnxModelInfo{
    //  Version of the default ONNX operator set ("ai.onnx") the model uses,
    //  0 if the model does not list it.
    int64_t opset_version = 0;
    //  The model graph.
    OnnxModelGraph graph;
};

//  Given ONNX model file raw bytes, parse the model and return its info: the graph
//  nodes, the weight tensor names, the input and output tensors, and where the graph
//  and each node are in `model_bytes`.
//  The returned `OnnxModelInfo` is useful for querying model properties and editing
//  the model.
//  Throws `ParseException` if the data is not a valid ONNX protobuf message.
OnnxModelInfo read_onnx_model_info(std::string_view model_bytes);


//  Whether `domain` is the default ONNX operator domain. Both spellings are allowed.
bool is_default_domain(std::string_view domain);


//  Return the bytes of a small ONNX model for unit tests. The model computes
//  y = HardSigmoid(HardSwish(x), alpha = 0.3, beta = 0.4) on an input x of shape
//  {1, "width"}, so it has both operators that `replace_hard_activations()` replaces.
//  Used by the unit tests of the model parsing and editing code.
std::string make_test_onnx_model();

void add_tests_ONNXModelParsing(UnitTestDatabase& database);


}
}
#endif
