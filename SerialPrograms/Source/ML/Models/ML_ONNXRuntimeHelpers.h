/*  ML ONNX Runtime Helpers
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Helper functions to work with ONNX Runtime library
 */

#ifndef PokemonAutomation_ML_ONNXRuntimeHelpers_H
#define PokemonAutomation_ML_ONNXRuntimeHelpers_H


#include <string>
#include <vector>
#include <sstream>
#include <onnxruntime_cxx_api.h>

namespace PokemonAutomation{
namespace ML{


// Options for creating an ONNX Runtime session (`Ort::Session`).
// Used by `create_session()`.
struct SessionOptions{
    // Path to the .onnx model file.
    std::string model_path;

    // If true, try GPU first before falling back to CPU.
    bool try_gpu = true;

#if __APPLE__
    // (GPU session only) replace ML nodes HardSwish and HardSigmoid to bypass
    // CoreML limitation.
    // ONNX Runtime 1.23's CoreML execution provider cannot run the two Hard
    // operators on GPU. It would run them on the CPU and split the model into
    // many small CoreML pieces around them, making the model run slower than
    // running entirely on the CPU. After replacing the ops, CoreML can run the
    // whole model, regaining GPU speed boost.
    bool coreml_replace_hard_activations = false;
#endif
};

// Create an ONNX Session with `options`, see `SessionOptions`.
// On macOS with GPU session, it will cache the compiled model in a cache folder.
// NOTE: it may throw `MLModelSessionCreationError` if failed to create session.
Ort::Session create_session(const SessionOptions& options);

// Handy function to create an ONNX Runtime tensor view class from a vector-like `buffer` object holding
// the tensor data and an array-like `shape` object that represents the dimension of the tensor.
template<typename T, class Buffer, class Shape>
Ort::Value create_tensor(const OrtMemoryInfo* memory_info, Buffer& buffer, const Shape& shape){
    return Ort::Value::CreateTensor<T>(memory_info, buffer.data(), buffer.size(),
        shape.data(), shape.size());
}


//  Print vector as std::string. Useful for printing debugging info on tensor shapes
template<typename T>
std::string to_string(std::vector<T>& vec){
    std::ostringstream os;
    os << "[";
    std::copy(vec.begin(), vec.end(), std::ostream_iterator<T>(os, ", "));
    os << "]";
    return os.str();
}

//  Print model input and output types and shapes to cout. Useful for debugging.
void print_model_input_output_info(const Ort::Session& session);



}
}
#endif
