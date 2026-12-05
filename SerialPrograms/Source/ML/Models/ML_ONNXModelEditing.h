/*  ML ONNX Model Editing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Read and edit ONNX model files directly in their protobuf encoding, without
 *  linking the ONNX or protobuf libraries.
 *
 *  We need to edit the model on macOS since some ML operators (e.g. HardSwish
 *  and HardSigmoid) are not supported by macOS GPU backend CoreML. They can be
 *  replaced here to regain full GPU support of the model on macOS.
 *
 *  ONNX Runtime has no public API to inspect or change a model before creating
 *  a session. So we parse the ONNX file format (protobuf message, as `ModelProto`
 *  in onnx.proto):
 *  https://protobuf.dev/programming-guides/encoding/
 *  https://github.com/onnx/onnx/blob/v1.18.0/onnx/onnx.proto
 *
 */

#ifndef PokemonAutomation_ML_ONNXModelEditing_H
#define PokemonAutomation_ML_ONNXModelEditing_H

#include <cstdint>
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

//  Overall ONNX model info, read by `read_onnx_model_info()`.
struct OnnxModelInfo{
    //  Version of the default ONNX operator set ("ai.onnx") the model uses,
    //  0 if the model does not list it.
    int64_t opset_version = 0;
    //  Every operator type in the model graph, e.g. "Conv", "HardSwish".
    //  Subgraphs (the bodies of If/Loop/Scan nodes) are not included.
    std::unordered_set<std::string> graph_node_op_types;
    //  The model input tensors.
    std::vector<OnnxModelIOTensor> input_tensors;
    //  The model output tensor names.
    std::vector<std::string> output_names;
};

//  Read the operator types, inputs and outputs of an ONNX model.
//  `model_bytes` is the whole content of an .onnx file.
//  Throws `ParseException` if the data is not a valid ONNX protobuf message.
OnnxModelInfo read_onnx_model_info(std::string_view model_bytes);


//  Given ONNX model file raw bytes, parse it and replace every HardSwish and
//  HardSigmoid node with the same math written with basic ops. Return the edited
//  file bytes.
//
//  This is needed because ONNX Runtime 1.23's CoreML backend cannot run the two
//  operators on GPU. It would run them on the CPU and split the model into many
//  small CoreML pieces, making the model run slower than running entirely on the
//  CPU. After replacing those ops, CoreML can run the whole model, regaining GPU
//  speed boost.
//
//  Returns the model unchanged if it has neither operator, or if it uses an ONNX
//  operator set older than 11 (where we cannot use Clip to replace the ops).
//  Throws ParseException if the data is not a valid ONNX protobuf message.
std::string replace_hard_activations(std::string_view model_bytes);


void add_tests_ONNXModelEditing(UnitTestDatabase& database);


}
}
#endif
