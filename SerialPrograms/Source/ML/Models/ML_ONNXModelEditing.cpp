/*  ML ONNX Model Editing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <unordered_set>
#include <vector>
#include <onnxruntime_cxx_api.h>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Strings/UniqueNames.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "ML_OrtEnv.h"
#include "ML_ONNXFieldNumbers.h"
#include "ML_ONNXProtoField.h"
#include "ML_ONNXModelParsing.h"
#include "ML_ONNXModelEditing.h"

namespace PokemonAutomation{
namespace ML{


namespace{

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

//  Register every node and tensor name already in the model graph in `unique_names`,
//  so the names of the new nodes and tensors don't clash with them.
void register_graph_names(const OnnxModelGraph& model_graph, UniqueNames& unique_names){
    for (const OnnxGraphNode& node : model_graph.nodes){
        unique_names.register_name(node.name);
        for (const std::string& node_output : node.outputs){
            unique_names.register_name(node_output);
        }
    }
    //  Together, the weight tensors and the model inputs are all the graph inputs.
    for (const std::string& weight_tensor_name : model_graph.weight_tensor_names){
        unique_names.register_name(weight_tensor_name);
    }
    for (const OnnxModelIOTensor& input_tensor : model_graph.input_tensors){
        unique_names.register_name(input_tensor.name);
    }
}

//  Return whether `node` is a HardSwish or HardSigmoid node that
//  `replace_hard_activations()` can replace.
bool is_replaceable_hard_activation(const OnnxGraphNode& node){
    return (node.op_type == "HardSwish" || node.op_type == "HardSigmoid") &&
        is_default_domain(node.domain) &&
        node.inputs.size() == 1 && node.outputs.size() == 1 &&
        !node.inputs[0].empty() && !node.outputs[0].empty();
}

//  Given a HardSwish or HardSigmoid `node`, append to the GraphProto `graph`
//  the nodes that compute the same math with Mul, Add and Clip to replace
//  the original node.
void write_hard_activation_replacement(
    std::string& graph, UniqueNames& unique_names, FloatConstants& constants,
    const OnnxGraphNode& node
){
    const std::string& node_input = node.inputs[0];
    const std::string& node_output = node.outputs[0];
    //  Name the new nodes and tensors after the node, or after its output if the node
    //  has no name.
    const std::string& prefix = node.name.empty() ? node_output : node.name;
    if (node.op_type == "HardSigmoid"){
        //  HardSigmoid(x) = Clip(alpha * x + beta, 0, 1)
        //  Defaults used in ONNX when the node does not set alpha or beta.
        const float ALPHA_DEFAULT = 0.2f;
        const float BETA_DEFAULT = 0.5f;
        const std::map<std::string, float>& attributes = node.float_attributes;
        auto alpha_iter = attributes.find("alpha");
        auto beta_iter = attributes.find("beta");
        write_hard_sigmoid(
            graph, unique_names, constants, node_input, node_output, prefix,
            alpha_iter == attributes.end() ? ALPHA_DEFAULT : alpha_iter->second,
            beta_iter == attributes.end() ? BETA_DEFAULT : beta_iter->second
        );
    }else{
        //  HardSwish(x) = x * HardSigmoid(x) with alpha = 1/6, beta = 0.5
        //               = x * Clip(x / 6 + 0.5, 0, 1)
        const float HARD_SWISH_ALPHA = 1.0f / 6;
        const float HARD_SWISH_BETA = 0.5f;
        const std::string gate = unique_names.make(prefix + "_pa_gate");
        write_hard_sigmoid(
            graph, unique_names, constants, node_input, gate, prefix,
            HARD_SWISH_ALPHA, HARD_SWISH_BETA
        );
        write_node(
            graph, "Mul", {node_input, gate},
            node_output, unique_names.make(prefix + "_pa_gate_mul")
        );
    }
}


}   //  anonymous namespace


std::string replace_hard_activations(
    std::string_view model_bytes,
    const OnnxModelInfo& model_info
){
    const int64_t MIN_OPSET_WITH_CLIP_BOUND_INPUTS = 11;
    if (model_info.opset_version < MIN_OPSET_WITH_CLIP_BOUND_INPUTS){
        //  We need to replace the broken ops using Clip op. But
        //  Clip takes its bounds as inputs only from opset 11.
        return std::string(model_bytes);
    }
    const OnnxModelGraph& model_graph = model_info.graph;
    std::vector<const OnnxGraphNode*> nodes_to_replace;
    for (const OnnxGraphNode& node : model_graph.nodes){
        if (is_replaceable_hard_activation(node)){
            nodes_to_replace.emplace_back(&node);
        }
    }
    if (nodes_to_replace.empty()){
        return std::string(model_bytes);
    }

    const OnnxByteRange& graph_byte_range = model_graph.byte_range;
    const OnnxByteRange& graph_content_byte_range = model_graph.content_byte_range;
    //  `model_info` must come from these model bytes. Check the graph's byte range so
    //  that a wrong `model_info` can't make the copies below read past the end of
    //  `model_bytes`.
    if (graph_byte_range.offset + graph_byte_range.size > model_bytes.size()){
        throw InternalProgramError(
            nullptr, PA_CURRENT_FUNCTION,
            "ONNX model info is not from these model bytes."
        );
    }

    //   1. Make the new graph: copy the old graph's bytes unchanged up to each node to
    //      replace, then write the new nodes in its place, so that the node order stays
    //      topological. Then add the constants the new nodes use.
    UniqueNames unique_names;
    register_graph_names(model_graph, unique_names);
    FloatConstants constants(unique_names);
    std::string new_graph;
    new_graph.reserve(graph_content_byte_range.size);
    //  Offset in `model_bytes` of the first graph byte not copied to `new_graph` yet.
    size_t uncopied_offset = graph_content_byte_range.offset;
    for (const OnnxGraphNode* node : nodes_to_replace){
        const OnnxByteRange& node_byte_range = node->byte_range;
        //  Add the bytes for the nodes not copied yet, up until the current node.
        new_graph += model_bytes.substr(
            uncopied_offset, node_byte_range.offset - uncopied_offset
        );
        write_hard_activation_replacement(new_graph, unique_names, constants, *node);
        uncopied_offset = node_byte_range.offset + node_byte_range.size;
    }
    const size_t graph_content_end =
        graph_content_byte_range.offset + graph_content_byte_range.size;
    new_graph += model_bytes.substr(uncopied_offset, graph_content_end - uncopied_offset);
    constants.write_new_constants(new_graph);

    //   2. Make the new model: the old model's bytes with the graph field swapped for
    //      the new graph.
    std::string new_model;
    new_model.reserve(
        model_bytes.size() - graph_content_byte_range.size + new_graph.size()
    );
    new_model += model_bytes.substr(0, graph_byte_range.offset);
    write_bytes_field(new_model, MODEL_GRAPH, new_graph);
    new_model += model_bytes.substr(graph_byte_range.offset + graph_byte_range.size);
    return new_model;
}


//
//  Unit Tests
//

namespace{

//  Run a model from `make_test_onnx_model()` on the CPU and return its output.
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


//  Given model info, return every operator type in its graph, e.g. {"Conv", "HardSwish"}.
std::unordered_set<std::string> collect_graph_op_types(const OnnxModelInfo& model_info){
    std::unordered_set<std::string> op_types;
    for (const OnnxGraphNode& node : model_info.graph.nodes){
        op_types.emplace(node.op_type);
    }
    return op_types;
}


//  `replace_hard_activations()` removes both operators and computes the same values.
class Test_ONNXModelEditing_ReplaceHardActivations : public UnitTest{
public:
    Test_ONNXModelEditing_ReplaceHardActivations()
        : UnitTest("ML::ONNXModelEditing::ReplaceHardActivations")
    {}
    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const std::string original = make_test_onnx_model();
        const std::string rewritten =
            replace_hard_activations(original, read_onnx_model_info(original));

        const OnnxModelInfo model_info = read_onnx_model_info(rewritten);
        const std::unordered_set<std::string> op_types =
            collect_graph_op_types(model_info);
        if (op_types != std::unordered_set<std::string>{"Add", "Clip", "Mul"}){
            std::string types;
            for (const std::string& type : op_types){
                types += type + " ";
            }
            return "Wrong operator types after the rewrite: " + types;
        }
        if (replace_hard_activations(rewritten, model_info) != rewritten){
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
    database.add<Test_ONNXModelEditing_ReplaceHardActivations>();
}


}
}
