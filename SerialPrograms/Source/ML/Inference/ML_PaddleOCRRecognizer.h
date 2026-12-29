/*  ML Paddle OCR Recognizer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Text recognition half of the PaddleOCR pipeline. It runs the recognition model on
 *  one line of text that is already cropped out and scaled to the model's input height.
 */

#ifndef PokemonAutomation_ML_PaddleOCRRecognizer_H
#define PokemonAutomation_ML_PaddleOCRRecognizer_H

#include <map>
#include <memory>
#include <string>
#include <onnxruntime_cxx_api.h>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "CommonFramework/Language.h"

namespace PokemonAutomation{
namespace ML{

struct SessionOptions;


//  The languages that share one PaddleOCR recognition model.
enum class LanguageGroup{
    English,
    //  Japanese, Simplified Chinese and Traditional Chinese.
    ChineseJapanese,
    //  Spanish, French, German and Italian.
    Latin,
    Korean,
};

//  Return the group of `language`.
//  Throws InternalProgramError if `language` is `Language::None` or not a language.
LanguageGroup language_to_languagegroup(Language language);


//  One session of a PaddleOCR recognition model. It takes inputs of any width or of one
//  fixed width. `PaddleOCRRecognizerVariants` creates them.
class PaddleOCRRecognizer{
public:
    //  The `input_width()` of a session that takes inputs of any width.
    static constexpr int ANY_INPUT_WIDTH = 0;

    //  Create a session of the recognition model with `options`, see `create_session()`.
    //  input_width: the width `options.fixed_dimensions` fixes the model input to, or
    //  `ANY_INPUT_WIDTH`.
    //  Throws `MLModelSessionCreationError` if the session cannot be created.
    PaddleOCRRecognizer(const SessionOptions& options, int input_width);

    //  The fixed input width, or `ANY_INPUT_WIDTH` if the session takes any width.
    int input_width() const{ return m_input_width; }

    //  Run the model on `input`, a float tensor of shape {1, 3, 48, width} (see
    //  `write_recognition_input_NCHW()`). With a fixed `input_width()`, the width must be
    //  exactly that. Return CTC probabilities of shape {1, time steps, classes}.
    //  Thread-safe. Throws `Ort::Exception` if ONNX Runtime fails.
    Ort::Value run(const Ort::Value& input) const;

private:
    //  See `input_width()`.
    int m_input_width;
    //  The ONNX Runtime session running the model. Mutable because `Ort::Session::Run()`
    //  is not const, although it is thread-safe.
    mutable Ort::Session m_session;
    //  Name of the model's input tensor, for `Ort::Session::Run()`.
    std::string m_input_name;
    //  Name of the model's output tensor, for `Ort::Session::Run()`.
    std::string m_output_name;
};


//  Give `PaddleOCRPipeline` the recognizer to use for each text line, by the line's width.
// Usually that is one recognizer that takes any width. On macOS with the GPU option on,
//  some models use one recognizer per fixed input width instead (see
//  ML_PaddleOCRRecognizer.cpp).
class PaddleOCRRecognizerVariants{
public:
    //  Given the recognition model file at `model_path` for `language_group`, prepare its
    //  recognizers.
    //  use_gpu: try the GPU first, see `create_session()`.
    //  Throws `MLModelSessionCreationError` if the recognizer that takes any width cannot
    //  be loaded. On macOS, also throws `FileException` or `ParseException` if the model
    //  file cannot be read or parsed.
    PaddleOCRRecognizerVariants(
        std::string model_path,
        bool use_gpu,
        LanguageGroup language_group
    );

    //  Return the recognizer for an input `width` pixels wide, loading it on first use.
    //  With fixed widths, it is the one of the next fixed width, e.g. 480 for 400. Pad the
    //  input on the right to its `input_width()`.
    //  Thread-safe. Throws like the `PaddleOCRRecognizer` constructor if a recognizer
    //  cannot be loaded.
    const PaddleOCRRecognizer& get_recognizer(int width);

private:
    //  A fixed-width recognizer, loaded on first use.
    struct FixedWidthEntry{
        //  Held while loading `recognizer`, so only one thread loads it. Loading takes
        //  seconds, so this is a `Mutex`: waiting threads sleep instead of spinning.
        Mutex lock;
        //  Null until loaded.
        std::unique_ptr<PaddleOCRRecognizer> recognizer;
    };

    //  Return the session options for a recognizer that takes inputs `input_width`
    //  pixels wide, or any width with `PaddleOCRRecognizer::ANY_INPUT_WIDTH`.
    SessionOptions create_session_options(int input_width) const;

    //  Path to the recognition model file.
    std::string m_model_path;
    //  Whether to try the GPU first.
    bool m_use_gpu;
    //  (CoreML fixes only) The model file's content with HardSwish and HardSigmoid
    //  rewritten. Every recognizer loads the model from it. Empty otherwise.
    std::string m_edited_model_bytes;
    //  (Fixed widths only) Name of the model input's batch dimension. Empty otherwise.
    std::string m_batch_dimension_name;
    //  (Fixed widths only) Name of the model input's width dimension. Empty otherwise.
    std::string m_width_dimension_name;
    //  The recognizer that takes any width. Null when using fixed widths.
    std::unique_ptr<PaddleOCRRecognizer> m_any_width_recognizer;
    //  Guards `m_input_width_to_entry`. Held only briefly to find or add an entry.
    SpinLock m_input_width_to_entry_lock;
    //  Input width -> its fixed-width recognizer. Entries are never removed, so each one
    //  stays at the same address.
    std::map<int, std::unique_ptr<FixedWidthEntry>> m_input_width_to_entry;
};


}
}
#endif
