/*  Cropped Image Matcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <iostream>
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/Tools/DebugDumper.h"
//#include "ImageDiff.h"
#include "ImageCropper.h"
#include "CroppedImageDictionaryMatcher.h"

//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace ImageMatch{



namespace{

//  Return whether the width / height ratios of two non-empty images differ by at most `max_factor`.
bool have_similar_aspect_ratio(const ImageViewRGB32& image0, const ImageViewRGB32& image1, double max_factor){
    //  Multiply both sides of `w0 / h0 <= w1 / h1 * max_factor` by `h0 * h1` to avoid the divisions.
    const double w0_h1 = (double)image0.width() * image1.height();
    const double w1_h0 = (double)image1.width() * image0.height();
    return w0_h1 <= w1_h0 * max_factor && w1_h0 <= w0_h1 * max_factor;
}

}


CroppedImageDictionaryMatcher::CroppedImageDictionaryMatcher(
    const WeightedExactImageMatcher::InverseStddevWeight& weight,
    double max_aspect_ratio_factor
)
    : m_weight(weight)
    , m_max_aspect_ratio_factor(max_aspect_ratio_factor)
{}
void CroppedImageDictionaryMatcher::add(const std::string& slug, const ImageViewRGB32& image_template, bool trim){
    if (!image_template){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Null image.");
    }
    auto iter = m_database.find(slug);
    if (iter != m_database.end()){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Duplicate slug: " + slug);
    }

    ImageViewRGB32 cropped = trim ? trim_image_alpha(image_template) : image_template;

#if 0
    if (slug == "hamburger"){
        image_template.save("matcher-original.png");
        cropped.save("matcher-cropped.png");
    }
#endif

    iter = m_database.emplace(
        std::piecewise_construct,
        std::forward_as_tuple(slug),
        std::forward_as_tuple(cropped.copy(), m_weight)
    ).first;
//    cout << iter->first << ": " << iter->second.stats().stddev.sum() << endl;
}



ImageMatchResult CroppedImageDictionaryMatcher::match(
    const ImageViewRGB32& image,
    double alpha_spread
) const{
    ImageMatchResult results;
    if (!image){
        return results;
    }

    if (STATIC_GLOBALS.IMAGE_DICTIONARY_MATCHING){
        std::cout << "CroppedImageDictionaryMatcher: match input image: " << std::endl;
        dump_debug_image(global_logger_command_line(), "CommonFramework/CroppedImageDictionaryMatcher", "match_input", image);
    }

    std::vector<ImageViewRGB32> crops = get_crop_candidates(image);

    if (STATIC_GLOBALS.IMAGE_DICTIONARY_MATCHING){
//        size_t c = 0;
        for (const ImageViewRGB32& crop : crops){
//            std::cout << "CroppedImageDictionaryMatcher: process input" << c << "image with background " << crop.background.to_string() << std::endl;
            dump_debug_image(global_logger_command_line(), "CommonFramework/CroppedImageDictionaryMatcher", "match_input_processed", crop);
//            c++;
        }
    }

    for (const auto& item : m_database){
        for (const ImageViewRGB32& crop : crops){
            //  filter out crops having different aspect ratios
            if (crop && !have_similar_aspect_ratio(crop, item.second.image_template(), m_max_aspect_ratio_factor)){
                continue;
            }
            double alpha = item.second.diff(crop);
            results.add(alpha, item.first);
            results.clear_beyond_spread(alpha_spread);
        }
    }

#if 0
    Color background;
    ImageViewRGB32 processed = cropped[0].image;
    background = cropped[0].background;

//    ImageRGB32 processed = process_image(image, background);
    if (STATIC_GLOBALS.IMAGE_DICTIONARY_MATCHING){
        std::cout << "CroppedImageDictionaryMatcher: process input image with background " << background.to_string() << std::endl;
        dump_debug_image(global_logger_command_line(), "CommonFramework/CroppedImageDictionaryMatcher", "match_input_processed", processed);
    }

    processed.save("processed.png");

    for (const auto& item : m_database){
#if 0
        if (item.first != "onion"){
            continue;
        }
#endif
        double alpha = item.second.diff(processed);
        results.add(alpha, item.first);
        results.clear_beyond_spread(alpha_spread);
    }
#endif

    if (STATIC_GLOBALS.IMAGE_DICTIONARY_MATCHING){
        std::cout << "CroppedImageDictionaryMatcher: results: " << std::endl;
        size_t count = 0;
        for (const auto& result : results.results){
            std::cout << "alpha=" << result.first << ", " << result.second << std::endl;
            const auto& image_template = m_database.find(result.second)->second.image_template();
            dump_debug_image(global_logger_command_line(), "CommonFramework/CroppedImageDictionaryMatcher", "match_result_" + std::to_string(count) + "_" + result.second, image_template);
            ++count;
        }
    }
    return results;
}






}
}
