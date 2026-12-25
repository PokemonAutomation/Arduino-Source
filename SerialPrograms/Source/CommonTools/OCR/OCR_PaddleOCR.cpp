/*  Threadpools for PaddleOCR
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "ML/Inference/ML_PaddleOCRPipeline.h"
#include "OCR_PaddleOCR.h"

namespace PokemonAutomation{
namespace OCR{



bool paddle_ocr_language_available(Language language){
    return ML::PaddleOCRPipeline::is_model_available(
        ML::language_to_languagegroup(language)
    );
}


// Global singleton managing the single PaddleOCR instance for each language group.
//   ocr_pool_lock protects the map 
struct PaddleOcrGlobals{
    SpinLock ocr_pool_lock;                       // Protects ocr_pool map.
    std::map<ML::LanguageGroup, ML::PaddleOCRPipeline> ocr_pool;   // One instance per language group.

    static PaddleOcrGlobals& instance(){
        static PaddleOcrGlobals globals;
        return globals;
    }
};

ML::PaddleOCRPipeline& ensure_paddle_ocr_instance(Language language){
    if (language == Language::None){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Attempted to call OCR without a language.");
    }

    ML::LanguageGroup language_group = ML::language_to_languagegroup(language);

    PaddleOcrGlobals& globals = PaddleOcrGlobals::instance();
    std::map<ML::LanguageGroup, ML::PaddleOCRPipeline>& ocr_pool = globals.ocr_pool;

    // Get or create the Paddle instance for this language group.
    std::map<ML::LanguageGroup, ML::PaddleOCRPipeline>::iterator iter;
    {
        WriteSpinLock lg(globals.ocr_pool_lock, "ensure_paddle_ocr_instances()");
        // std::lock_guard<Mutex> lg(globals.ocr_pool_lock);
        iter = ocr_pool.find(language_group);
        if (iter == ocr_pool.end()){
            // This is creating a Paddle instance while under a lock; it isn't ideal if we need to run OCR on different languages at the same time. 
            // In practice, however, this doesn't really happen in our code base.
            iter = ocr_pool.try_emplace(language_group, language_group).first;
        }
    }

    return iter->second;
}


std::string paddle_ocr_read(Language language, const ImageViewRGB32& image, PageSegMode psm){
//    static size_t c = 0;
//    image.save("ocr-" + std::to_string(c++) + ".png");

    ML::PaddleOCRPipeline& paddle_instance = ensure_paddle_ocr_instance(language);
    
    // Run inference with the paddle model. 
    // PaddleOCR with Onnx is threadsafe, so a single instance can be called by multiple threads.
    std::string ret;
    switch (psm){
    case PageSegMode::AUTO:
    case PageSegMode::SINGLE_BLOCK:
    case PageSegMode::SINGLE_COLUMN:
        // Multi-line: run text detection first, then recognize each line.
        ret = paddle_instance.recognize_multiline(language, image);
        break;
    default:
        // Single line: the image is already cropped to the text, skip detection.
        ret = paddle_instance.recognize(language, image);
    }

//    global_logger_tagged().log(ret);

    return ret;
}




void clear_paddle_ocr_cache(){
    PaddleOcrGlobals& globals = PaddleOcrGlobals::instance();
    std::map<ML::LanguageGroup, ML::PaddleOCRPipeline>& ocr_pool = globals.ocr_pool;
    WriteSpinLock lg(globals.ocr_pool_lock, "clear_paddle_ocr_cache()");
    // std::lock_guard<Mutex> lg(globals.ocr_pool_lock);
    ocr_pool.clear();  // Destroys all pools and their instances.
}




}
}




