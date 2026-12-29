/*  ML Paddle OCR Recognizer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The recognition models are PP-OCRv5 rec: the mobile models for English, the Latin
 *  languages and Korean, and the server model for Chinese and Japanese. Each takes an
 *  input of shape {batch, 3 colors, 48 pixels high, any width}.
 *
 *  Usually `PaddleOCRRecognizerVariants` gives one recognizer that takes any width.
 *  But on macOS with the GPU option on, the mobile models need two fixes to run fast
 *  and correctly on the macOS GPU ML backend CoreML:
 *  1. CoreML cannot run their HardSwish and HardSigmoid nodes. ONNX Runtime 1.23 would
 *     run those on the CPU and split the model into many small CoreML pieces around
 *     them, making it slower than running the whole model on the CPU.
 *     `replace_hard_activations()` rewrites those nodes into operators CoreML can run,
 *     with the same math. The model is rewritten once and kept in memory.
 *  2. CoreML computes GlobalAveragePool and GlobalMaxPool wrongly when the height or
 *     width of their input is dynamic (seen with ONNX Runtime 1.23.2 and the
 *     "NeuralNetwork" model format on macOS 26). Every text line then comes back empty
 *     or cut off. So there is one fixed-width recognizer per width bucket (see
 *     `fixed_recognition_width()`), each loaded the first time a line needs it.
 *     e.g. an English line 250 pixels wide runs on the 320-wide recognizer. Lines 400
 *     and 450 pixels wide run on the 480-wide one.
 */

#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Filesystem/FileIO.h"
#include "CommonFramework/Logging/Logger.h"
#include "ML/Models/ML_ONNXModelEditing.h"
#include "ML/Models/ML_ONNXModelParsing.h"
#include "ML/Models/ML_ONNXRuntimeHelpers.h"
#include "ML_PaddleOCRRecognizer.h"

namespace PokemonAutomation{
namespace ML{


LanguageGroup language_to_languagegroup(Language language){
    switch(language){
    case Language::None:
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Attempted to call OCR without a language.");
    case Language::English:
        return LanguageGroup::English;
    case Language::Japanese:
        return LanguageGroup::ChineseJapanese;
    case Language::Spanish:
        return LanguageGroup::Latin;
    case Language::French:
        return LanguageGroup::Latin;
    case Language::German:
        return LanguageGroup::Latin;
    case Language::Italian:
        return LanguageGroup::Latin;
    case Language::Korean:
        return LanguageGroup::Korean;
    case Language::ChineseSimplified:
        return LanguageGroup::ChineseJapanese;
    case Language::ChineseTraditional:
        return LanguageGroup::ChineseJapanese;
    default:
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Attempted to call OCR on an unknown language.");
    }
}


namespace{

#if __APPLE__
//  Return whether `language_group` uses a PP-OCRv5 mobile recognition model ("english",
// "latin" or "korean" in `PaddleOCRPipeline::get_paths()`). Chinese and Japanese use
//  the server model "chinese" instead. Keep this in sync with
//  `PaddleOCRPipeline::get_paths()`.
//  Only the mobile models need the CoreML fixes, see the top of this file.
bool uses_mobile_recognition_model(LanguageGroup language_group){
    return language_group != LanguageGroup::ChineseJapanese;
}

//  Given the model info of a recognition model, find the names of the batch and width
//  dimensions of its input. The input should have the shape
// {batch, 3 colors, 48 pixels high, width}, with the batch and width dynamic and named,
//  e.g. "DynamicDimension.0" and "DynamicDimension.1".
//  Returns false if the model's first input does not look like that.
bool find_input_dimension_names(
    const OnnxModelInfo& model_info,
    std::string& batch_dimension_name,
    std::string& width_dimension_name
){
    const std::vector<OnnxModelIOTensor>& input_tensors = model_info.graph.input_tensors;
    if (input_tensors.empty()){
        return false;
    }
    const std::vector<OnnxDimension>& input_shape = input_tensors[0].shape;
    const size_t INPUT_RANK = 4;
    if (input_shape.size() != INPUT_RANK){
        return false;
    }
    const OnnxDimension& batch_dimension = input_shape[0];
    const OnnxDimension& color_dimension = input_shape[1];
    const OnnxDimension& height_dimension = input_shape[2];
    const OnnxDimension& width_dimension = input_shape[3];
    const int64_t COLOR_CHANNELS = 3;
    const int64_t INPUT_HEIGHT = 48;
    if (batch_dimension.name.empty() || color_dimension.size != COLOR_CHANNELS ||
        height_dimension.size != INPUT_HEIGHT || width_dimension.name.empty()
    ){
        return false;
    }
    batch_dimension_name = batch_dimension.name;
    width_dimension_name = width_dimension.name;
    return true;
}
#endif

//  Round a recognition input width up to one of a few fixed widths, for fixed-width
//  recognizers (see the top of this file). The widths start at 320, the width
//  every input is padded to anyway, and each next one is 1.5x the last, rounded up to a
//  multiple of 32: 320, 480, 736, 1120, 1696, ...
//  Each width needs its own session, which takes about a second to build the first
//  time, so few widths keep loading fast. Padding an input to the next width costs at
//  most 1.5x the model run time. The extra padding is the same zero padding on the right
//  that PaddleOCR itself adds when it recognizes lines of different widths in one batch.
int fixed_recognition_width(int width){
    //  `PaddleOCRPipeline` pads every input to at least this width anyway.
    const int SMALLEST_FIXED_WIDTH = 320;
    const int WIDTH_MULTIPLE = 32;
    int fixed_width = SMALLEST_FIXED_WIDTH;
    while (fixed_width < width){
        //  Grow by 1.5x, then round up to a multiple of `WIDTH_MULTIPLE`.
        const int grown_width = fixed_width * 3 / 2;
        const int multiples = (grown_width + WIDTH_MULTIPLE - 1) / WIDTH_MULTIPLE;
        fixed_width = multiples * WIDTH_MULTIPLE;
    }
    return fixed_width;
}

}   //  anonymous namespace



PaddleOCRRecognizer::PaddleOCRRecognizer(const SessionOptions& options, int input_width)
    : m_input_width(input_width)
    , m_session(create_session(options))
    , m_input_name(m_session.GetInputNameAllocated(0, Ort::AllocatorWithDefaultOptions{}).get())
    , m_output_name(m_session.GetOutputNameAllocated(0, Ort::AllocatorWithDefaultOptions{}).get())
{}

Ort::Value PaddleOCRRecognizer::run(const Ort::Value& input) const{
    const char* input_names[] = {m_input_name.c_str()};
    const char* output_names[] = {m_output_name.c_str()};
    std::vector<Ort::Value> outputs = m_session.Run(
        Ort::RunOptions{nullptr},
        input_names,
        &input,
        1,
        output_names,
        1
    );
    return std::move(outputs[0]);
}



PaddleOCRRecognizerVariants::PaddleOCRRecognizerVariants(
    std::string model_path,
    bool use_gpu,
    [[maybe_unused]] LanguageGroup language_group
)
    : m_model_path(std::move(model_path))
    , m_use_gpu(use_gpu)
{
    bool use_fixed_widths = false;

#if __APPLE__
    //  Apply the CoreML fixes, see the top of this file. Read and parse the model file
    //  only once, here. Its info gives both the nodes to rewrite and the names of the
    //  input dimensions to fix. The recognizers then load the rewritten bytes.
    if (m_use_gpu && uses_mobile_recognition_model(language_group)){
        const std::string model_file_bytes = file_to_string(m_model_path);
        const OnnxModelInfo model_info = read_onnx_model_info(model_file_bytes);
        m_edited_model_bytes = replace_hard_activations(model_file_bytes, model_info);
        //  The rewrite does not change the model inputs, so `model_info` still has the
        //  right input dimension names.
        use_fixed_widths = find_input_dimension_names(
            model_info, m_batch_dimension_name, m_width_dimension_name
        );
        if (use_fixed_widths){
            global_logger_tagged().log(
                "Using fixed-width PaddleOCR recognizers on CoreML for " + m_model_path
            );
        }else{
            global_logger_tagged().log(
                "PaddleOCR recognition model has an unexpected input shape. CoreML may "
                "compute it wrongly: " + m_model_path,
                LogLevel::Error
            );
        }
    }
#endif

    if (!use_fixed_widths){
        m_any_width_recognizer = std::make_unique<PaddleOCRRecognizer>(
            create_session_options(PaddleOCRRecognizer::ANY_INPUT_WIDTH),
            PaddleOCRRecognizer::ANY_INPUT_WIDTH
        );
    }
}

const PaddleOCRRecognizer& PaddleOCRRecognizerVariants::get_recognizer(int width){
    if (m_any_width_recognizer){
        return *m_any_width_recognizer;
    }
    const int input_width = fixed_recognition_width(width);

    //  Find the entry of this width, or add it. Most calls find an existing entry
    //  under the read lock. Only adding a new width takes the write lock.
    FixedWidthEntry* entry = nullptr;
    {
        ReadSpinLock read_guard(
            m_input_width_to_entry_lock, "PaddleOCRRecognizerVariants::get_recognizer()"
        );
        const auto entry_iter = m_input_width_to_entry.find(input_width);
        if (entry_iter != m_input_width_to_entry.end()){
            entry = entry_iter->second.get();
        }
    }
    if (entry == nullptr){
        WriteSpinLock write_guard(
            m_input_width_to_entry_lock, "PaddleOCRRecognizerVariants::get_recognizer()"
        );
        std::unique_ptr<FixedWidthEntry>& entry_slot =
            m_input_width_to_entry[input_width];
        if (!entry_slot){
            entry_slot = std::make_unique<FixedWidthEntry>();
        }
        entry = entry_slot.get();
    }

    //  Load the recognizer holding only this width's lock, so threads that need other
    //  widths don't wait for it.
    std::lock_guard<Mutex> entry_guard(entry->lock);
    if (!entry->recognizer){
        global_logger_tagged().log(
            "Loading PaddleOCR recognition model for input width " +
            std::to_string(input_width) + ": " + m_model_path
        );
        entry->recognizer = std::make_unique<PaddleOCRRecognizer>(
            create_session_options(input_width), input_width
        );
    }
    return *entry->recognizer;
}

SessionOptions PaddleOCRRecognizerVariants::create_session_options(int input_width) const{
    if (input_width == PaddleOCRRecognizer::ANY_INPUT_WIDTH){
        return SessionOptions{
            .model_path = m_model_path,
            .model_bytes = m_edited_model_bytes,
            .try_gpu = m_use_gpu,
        };
    }

    //  `PaddleOCRPipeline` recognizes one text line per model run.
    const int64_t BATCH_SIZE = 1;
    return SessionOptions{
        .model_path = m_model_path,
        .model_bytes = m_edited_model_bytes,
        .try_gpu = m_use_gpu,
        .fixed_dimensions = {
            {m_batch_dimension_name, BATCH_SIZE},
            {m_width_dimension_name, input_width},
        },
#if __APPLE__
        //  With the input size fixed, CoreML can use the "MLProgram" model format, which
        //  computes in 32-bit floats. With HardSwish and HardSigmoid rewritten it then
        //  runs the whole model at once. Measured with ONNX Runtime 1.23.2 on an Apple M-series chip, a
        //  448-wide line of the English model takes about 3 ms, vs about 12 ms on the
        //  CPU, or about 20 ms on CoreML without the rewrite.
        .coreml_ml_program = true,
        //  CoreML compiles a different model for each width, so each width needs its own
        //  cache folder.
        .model_name_suffix = "_width" + std::to_string(input_width),
#endif
    };
}


}
}
