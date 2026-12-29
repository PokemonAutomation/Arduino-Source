/*  ML ONNX Runtime Helpers
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Helper functions to work with ONNX Runtime library
 */

#ifndef PokemonAutomation_ML_ONNXRuntimeHelpers_H
#define PokemonAutomation_ML_ONNXRuntimeHelpers_H


#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <sstream>
#include <onnxruntime_cxx_api.h>

namespace PokemonAutomation{
namespace ML{


//  Options for creating an ONNX Runtime session (`Ort::Session`).
//  Used by `create_session()`.
struct SessionOptions{
    //  Path to the .onnx model file.
    std::string model_path;

    //  Raw bytes of the loaded model file from `model_path`.
    //  If not empty, load the model from these bytes instead of reading `model_path`.
    //  This can be useful if you want to query or edit the model beforehand and avoid
    //  saving and re-reading the file.
    //  The bytes only need to stay valid until `create_session()` returns.
    std::string_view model_bytes = {};

    //  If true, try GPU first before falling back to CPU.
    bool try_gpu = true;

    // Give dynamic input dimensions of the model a fixed size,
    //  e.g. {{"DynamicDimension.0", 1}, {"DynamicDimension.1", 480}}.
    //  See `OnnxDimension` in ML_ONNXModelParsing.h for more details.
    
    //  Every run of the session must then use inputs of exactly these sizes.
    //  On macOS, the ML backend CoreML could have issues running models with
    //  dynamic input dimensions. So we needs this.
    std::vector<std::pair<std::string, int64_t>> fixed_dimensions = {};

#if __APPLE__
    //  (GPU session only) Have CoreML use its newer model format "MLProgram" instead of
    //  the default "NeuralNetwork" format to run the model. MLProgram computes in 32-bit
    //  floats on the GPU (NeuralNetwork uses 16-bit floats there) and supports more
    //  operators. But ONNX Runtime 1.23 can only build it when every input dimension is
    //  fixed (`fixed_dimensions`), and it fails to build some models, e.g. ones with a
    //  MaxPool that rounds its output size up ("ceil_mode").
    bool coreml_ml_program = false;

    //  (GPU session only) Change the CoreML's compiled model cache mechanism as if
    //  the model file were named <stem><model_name_suffix><extension>. Useful for
    //  caching different model variants of the same model.
    std::string model_name_suffix = {};
#endif
};

//  Create an ONNX Session with `options`, see `SessionOptions`.
//  On macOS with GPU session, it will cache the compiled model in a cache folder.
//  NOTE: it may throw `MLModelSessionCreationError` if failed to create session.
Ort::Session create_session(const SessionOptions& options);

//  Handy function to create an ONNX Runtime tensor view class from a vector-like `buffer` object holding
//  the tensor data and an array-like `shape` object that represents the dimension of the tensor.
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
