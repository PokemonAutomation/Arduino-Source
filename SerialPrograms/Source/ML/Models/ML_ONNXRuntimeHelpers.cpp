/*  ML ONNX Runtime Helpers
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Helper functions to work with ONNX Runtime library
 */

#include <iostream>
#include <optional>
#include <string>
#include <fstream>
#include <onnxruntime_cxx_api.h>
#include "3rdParty/ONNX/OnnxToolsPA.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Filesystem/FileIO.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/Logging/Logger.h"
#include "ML_ModelCache.h"
#include "ML_ONNXModelEditing.h"
#include "ML_OrtEnv.h"
#include "ML_ONNXRuntimeHelpers.h"

namespace PokemonAutomation{
namespace ML{



// Create an ONNX SessionOptions
// - On macOS, will use CoreML as the backend.
// - On Windows or Linux, will try CUDA first (NVIDIA GPUs), then DirectML (all GPU vendors),
//   then fall back to CPU.
// model_cache_path: (macOS only) the folder CoreML saves the compiled model into.
//   Use `ModelCacheFolder` in ML_ModelCache.h to provide a different folder for each model.
//   Pass an empty string to not cache the compiled model.
Ort::SessionOptions create_gpu_session_options(const std::string& model_cache_path){
    Ort::SessionOptions so;

    if (!model_cache_path.empty()){
        auto& logger = global_logger_tagged();
        logger.log("Set potential model cache path in session options: " + model_cache_path);
    }

#if __APPLE__
    // create session using Apple ML acceleration library CoreML
    std::unordered_map<std::string, std::string> provider_options;
    // See for provider options: https://onnxruntime.ai/docs/execution-providers/CoreML-ExecutionProvider.html
    // "NeuralNetwork" is a faster ModelFormat than "MLProgram".
    provider_options["ModelFormat"] = std::string("NeuralNetwork");
    if (!model_cache_path.empty()){
        provider_options["ModelCacheDirectory"] = model_cache_path;
    }

    // provider_options["MLComputeUnits"] = "ALL";
    // provider_options["RequireStaticInputShapes"] = "0";
    // provider_options["EnableOnSubgraphs"] = "0";
    so.AppendExecutionProvider("CoreML", provider_options);
    std::cout << "Using CoreML execution provider for GPU acceleration" << std::endl;
#elif _WIN32
    // Try CUDA first for NVIDIA GPUs (best performance)
    // CUDA requires NVIDIA GPU and CUDA runtime installation
    // See: https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html
    bool cuda_available = false;
    try{
        OrtCUDAProviderOptions cuda_options{};
        cuda_options.device_id = 0;
        so.AppendExecutionProvider_CUDA(cuda_options);
        std::cout << "Using CUDA execution provider for GPU acceleration" << std::endl;
        cuda_available = true;
    }catch (const Ort::Exception& e){
        std::cout << "CUDA execution provider not available: " << e.what() << std::endl;
    }

    bool rocm_available = false;
    if (!cuda_available){
        // Try ROCm next for AMD GPUs
        // See: https://onnxruntime.ai/docs/execution-providers/ROCm-ExecutionProvider.html
        try{
            OrtROCMProviderOptions rocm_options{};
            rocm_options.device_id = 0;
            so.AppendExecutionProvider_ROCM(rocm_options);
            std::cout << "Using ROCm execution provider for GPU acceleration" << std::endl;
            rocm_available = true;
        }catch (const Ort::Exception& e){
            std::cout << "ROCm execution provider not available: " << e.what() << std::endl;
        }
    }

    // Fallback to DirectML for all GPU vendors (NVIDIA, AMD, Intel)
    // DirectML is built into Windows 10 1903+ and requires no additional runtime installation
    // See: https://onnxruntime.ai/docs/execution-providers/DirectML-ExecutionProvider.html
    if (!cuda_available and !rocm_available){
        try{
            so.AppendExecutionProvider("DML");
            std::cout << "Using DirectML execution provider for GPU acceleration" << std::endl;
        }catch (const Ort::Exception& e){
            std::cout << "DirectML execution provider not available, falling back to CPU: " << e.what() << std::endl;
        }
    }
#elif defined(__linux__)
    // Try CUDA first for NVIDIA GPUs (best performance)
    // See: https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html
    try{
        OrtCUDAProviderOptions cuda_options{};
        cuda_options.device_id = 0;
        so.AppendExecutionProvider_CUDA(cuda_options);
        std::cout << "Using CUDA execution provider for GPU acceleration" << std::endl;
    }catch (const Ort::Exception& e){
        std::cout << "CUDA execution provider not available, trying ROCm: " << e.what() << std::endl;

        // Try ROCm next for AMD GPUs
        // See: https://onnxruntime.ai/docs/execution-providers/ROCm-ExecutionProvider.html
        try{
            OrtROCMProviderOptions rocm_options{};
            rocm_options.device_id = 0;
            so.AppendExecutionProvider_ROCM(rocm_options);
            std::cout << "Using ROCm execution provider for GPU acceleration" << std::endl;
        }catch (const Ort::Exception& e){
            std::cout << "ROCm execution provider not available, falling back to CPU: " << e.what() << std::endl;
        }
    }
#endif

    return so;
}

Ort::Session create_session(const SessionOptions& options){
    const std::string& model_path = options.model_path;
    auto onnx_path = str_to_onnx_str(model_path);
    auto& logger = global_logger_tagged();
    logger.log("Creating Ort::session from model " + model_path);

    // Attempt 1. using GPU.
    if (options.try_gpu){
        // Only CoreML (macOS) saves compiled models into a cache folder. Other execution
        // providers ignore it, so skip hashing the model and touching the cache there.
#if __APPLE__
        ModelCacheFolder cache(ML_MODEL_CACHE_PATH(), model_path);
        const std::string model_cache_path = cache.path();
#else
        const std::string model_cache_path;
#endif

        try{
            logger.log("Attempting to create Ort::Session with GPU acceleration...");
            Ort::SessionOptions gpu_options = create_gpu_session_options(model_cache_path);
            gpu_options.DisablePerSessionThreads();

            // The bytes of the model if we need to edit it before ONNX Runtime loads it:
            std::string edited_model;
#if __APPLE__
            if (options.coreml_replace_hard_activations){
                edited_model = replace_hard_activations(file_to_string(model_path));
            }
#endif
            Ort::Session session = edited_model.empty()
                ? Ort::Session(global_ort_env(), onnx_path.c_str(), gpu_options)
                : Ort::Session(global_ort_env(), edited_model.data(), edited_model.size(), gpu_options);
            logger.log("Ort::Session created");
            // When Ort::Session is created, CoreML has written its model cache.
#if __APPLE__
            cache.mark_complete();
#endif
            // Session created. Exit the function:
            return session;
        }catch (const Ort::Exception& e){
            logger.log("GPU Session creation failed: " + std::string(e.what()));
            logger.log("Falling back to CPU execution...");
            // Do not throw yet. Fall through to the CPU execution block below
        }catch (const Exception& e){
            // e.g. the model file could not be read or parsed for `replace_hard_activations()`.
            logger.log("GPU Session creation failed: " + e.to_str());
            logger.log("Falling back to CPU execution...");
        } catch (...){
            logger.log("Unknown GPU initialization failure. Falling back to CPU...");
        }
#if __APPLE__
        // The model cache may be broken (e.g. the app errored while writing it).
        // Delete it so the next load rebuilds it instead of failing on it forever.
        cache.discard();
#endif
    }

    // Attempt 2. CPU fallback
    try {
        logger.log("Creating dedicated CPU-only session...");
        
        Ort::SessionOptions cpu_options;
        cpu_options.DisablePerSessionThreads();
        
        Ort::Session session{global_ort_env(), onnx_path.c_str(), cpu_options};
        logger.log("Ort::Session created");
        return session;
    }
    catch (const Ort::Exception& e){
        logger.log("CRITICAL: CPU fallback failed completely: " + std::string(e.what()));
        throw MLModelSessionCreationError(&logger, model_path);
    }
    catch (...){
        logger.log("CRITICAL: Unknown failure during CPU session fallback.");
        throw MLModelSessionCreationError(&logger, model_path);
    }
}


void print_model_input_output_info(const Ort::Session& session){
    const auto input_names = session.GetInputNames();
    const auto output_names = session.GetOutputNames();

    for (size_t i = 0; i < input_names.size(); ++i){
        Ort::TypeInfo type_info = session.GetInputTypeInfo(i);
        auto tensor_info = type_info.GetTensorTypeAndShapeInfo();
        std::vector<int64_t> input_dims = tensor_info.GetShape();

        std::cout << "Input " << i << ": " << input_names[i] << " Type " << tensor_info.GetElementType() <<  " Shape: [";
        for (size_t j = 0; j < input_dims.size(); ++j){
            std::cout << input_dims[j];
            if (j < input_dims.size() - 1){
                std::cout << ", ";
            }
        }
        std::cout << "]" << std::endl;
    }

    for (size_t i = 0; i < output_names.size(); ++i){
        Ort::TypeInfo type_info = session.GetOutputTypeInfo(i);
        auto tensor_info = type_info.GetTensorTypeAndShapeInfo();
        std::vector<int64_t> output_dims = tensor_info.GetShape();

        std::cout << "Output " << i << ": " << input_names[i] << " Type " << tensor_info.GetElementType() <<  " Shape: [";
        for (size_t j = 0; j < output_dims.size(); ++j){
            std::cout << output_dims[j];
            if (j < output_dims.size() - 1){
                std::cout << ", ";
            }
        }
        std::cout << "]" << std::endl;
    }
}




}
}
