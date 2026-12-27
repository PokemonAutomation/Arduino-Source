/*  Waterfill Process
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <iostream>
#include "Common/Cpp/Color.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Session.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Types.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/Tools/DebugDumper.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/ImageMatch/ExactImageMatcher.h"
#include "CommonTools/ImageMatch/WaterfillTemplateMatcher.h"
#include "WaterfillUtilities.h"

using std::cout;
using std::endl;

namespace PokemonAutomation{

using namespace Kernels::Waterfill;


std::pair<PackedBinaryMatrix, size_t> remove_center_pixels(
    const WaterfillObject& object,
    size_t num_pixels_to_remove
){
    PackedBinaryMatrix matrix = object.packed_matrix();
    size_t width = matrix.width();
    size_t height = matrix.height();
//    cout << matrix.dump() << endl;

    //  Sort all pixels by distance from center.
    size_t center_x = (size_t)(object.center_of_gravity_x() - object.min_x);
    size_t center_y = (size_t)(object.center_of_gravity_y() - object.min_y);
    std::vector<uint64_t> distances;
    distances.reserve(object.area);
    for (size_t r = 0; r < height; r++){
        for (size_t c = 0; c < width; c++){
            if (matrix.get(c, r)){
                size_t dist_x = c - center_x;
                size_t dist_y = r - center_y;
                uint64_t distance_sqr = (uint64_t)dist_x*dist_x + (uint64_t)dist_y*dist_y;
                distances.emplace_back(distance_sqr);
            }
        }
    }

//    cout << "total = " << total << endl;

    //  Filter out pixels close to center
    size_t count = 0;
    uint64_t distance_sqr_th = 0;
    for (uint64_t item : distances){
        count++;
        if (count >= num_pixels_to_remove){
            distance_sqr_th = item;
            break;
        }
    }
    for (size_t r = 0; r < height; r++){
        for (size_t c = 0; c < width; c++){
            size_t dist_x = c - center_x;
            size_t dist_y = r - center_y;
            uint64_t distance_sqr = (uint64_t)dist_x*dist_x + (uint64_t)dist_y*dist_y;
            if (distance_sqr < distance_sqr_th){
                matrix.set(c, r, false);
            }
        }
    }

    return std::pair<PackedBinaryMatrix, size_t>(std::move(matrix), distance_sqr_th);
}


namespace{

void dump_inputs(
    const ImageViewRGB32& image,
    const std::vector<std::pair<uint32_t, uint32_t>>& filters,
    const std::pair<size_t, size_t>& area_thresholds,
    double rmsd_threshold
){
    dump_debug_image(global_logger_command_line(), "CommonFramework/match_template_by_waterfill", "input_image", image);
    cout << "Use " << filters.size() << " filter(s), area range ("
                << area_thresholds.first << ", ";
    if (area_thresholds.second == SIZE_MAX){
        cout << "SIZE_MAX";
    }else{
        cout << area_thresholds.second;
    }
    cout << "), rmsd threshold " << rmsd_threshold << endl;
    
}

void dump_object(
    const WaterfillObject& object,
    const ImageViewRGB32& image,
    const std::pair<size_t, size_t>& area_thresholds
){
    cout << "Object WxH: " << object.width() << " x " << object.height() << ", area: " << object.area;
    if (area_thresholds.second == SIZE_MAX){
        cout << " vs threshold SIZE_MAX" << endl;
    }else{
        cout << "Object area: " << object.area << " vs threshold " << area_thresholds.second << endl;
    }

    cout << "object binary matrix WxH: " << object.object->width() << " x " << object.object->height() << endl;

    ImageRGB32 filtered_image = image.copy();
    // set background pixels to transparent and black so we can debug
    // whether the binary mask of the object works as intended
    filter_by_mask(object.object->submatrix(0, 0, image.width(), image.height()), filtered_image, Color(0), true);
    dump_debug_image(global_logger_command_line(), "CommonFramework/match_template_by_waterfill",
        "waterfillobject", filtered_image);
}

//  The code of both `match_template_by_waterfill()` and `match_template_masked_by_waterfill()`.
//  If `masked_matcher` is null, it skips the masked RMSD check and ignores `rmsd_masked_threshold`.
bool match_template_by_waterfill_impl(
    Resolution input_resolution,
    const ImageViewRGB32& image,
    const ImageMatch::WaterfillTemplateMatcher& matcher,
    const ImageMatch::ExactImageMatcher* masked_matcher,
    const std::vector<std::pair<uint32_t, uint32_t>>& filters,
    const std::pair<size_t, size_t>& area_thresholds,
    double rmsd_threshold,
    double rmsd_masked_threshold,
    std::function<bool(WaterfillObject& object)> check_matched_object)
{
    const bool debug_mode = STATIC_GLOBALS.IMAGE_TEMPLATE_MATCHING;
    if (debug_mode){
        cout << "============ match_template_by_waterfill ============" << endl;
        dump_inputs(image, filters, area_thresholds, rmsd_threshold);
        if (masked_matcher){
            cout << "Masked rmsd threshold " << rmsd_masked_threshold << endl;
        }
    }

    std::vector<PokemonAutomation::PackedBinaryMatrix> matrices = compress_rgb32_to_binary_range(image, filters);

    bool detected = false;
    bool stop_match = false;
    size_t num_waterfill_objects_found = 0;
    for (size_t i_matrix = 0; i_matrix < matrices.size(); i_matrix++){
        PackedBinaryMatrix& matrix = matrices[i_matrix];
        if (debug_mode){
            ImageRGB32 filtered_image = image.copy();
            // set background pixels to transparent and black so we can debug
            // whether the image filter works as intended
            filter_by_mask(matrix, filtered_image, Color(0), true);
            dump_debug_image(global_logger_command_line(), "CommonFramework/match_template_by_waterfill",
                "input_image_filtered_" + std::to_string(i_matrix), filtered_image);
        }

        std::unique_ptr<WaterfillSession> session = make_WaterfillSession();
        WaterfillObject object;
        const size_t min_area = area_thresholds.first;
        //  In debug mode, also get the objects that are too large, so that `dump_object()` shows them.
        const size_t max_area = debug_mode ? SIZE_MAX : area_thresholds.second;
        session->set_source(matrix);
        auto finder = session->make_iterator(min_area, max_area);
        //  The masked RMSD check reads each object's own pixels.
        const bool keep_object_matrix = debug_mode || masked_matcher != nullptr;
        while (finder->find_next(object, keep_object_matrix)){
            num_waterfill_objects_found++;
            if (debug_mode){
                cout << "------------ Matching One WaterfillObject ------------" << endl;
                dump_object(object, image, area_thresholds);
            }

            //  Only debug mode gets objects that are too large.
            if (object.area > area_thresholds.second){
                continue;
            }

            const  double rmsd = matcher.rmsd_original(input_resolution, image, object);
            bool matched = rmsd < rmsd_threshold;
            if (debug_mode){
                cout << "Final rmsd: " << rmsd << " vs threshold " << rmsd_threshold << endl;
            }
            if (matched && masked_matcher){
                //  Crop the object's bounding box and make the pixels that are not the object's own transparent, so
                //  the masked RMSD compares the object's shape too.
                ImageRGB32 object_image = extract_box_reference(image, object).copy();
                filter_by_mask(object.packed_matrix(), object_image, Color(0), true);
                const double rmsd_masked = masked_matcher->rmsd_masked(object_image);
                matched = rmsd_masked < rmsd_masked_threshold;
                if (debug_mode){
                    dump_debug_image(global_logger_command_line(), "CommonFramework/match_template_by_waterfill",
                        "rmsd_masked_input", object_image);
                    cout << "Masked rmsd: " << rmsd_masked << " vs threshold " << rmsd_masked_threshold << endl;
                }
            }
            if (debug_mode){
                cout << "------------ End of Matching one WaterfillObject ------------" << endl;
            }

            if (matched){
                detected = true; 
                if (check_matched_object(object)){
                    stop_match = true;
                    break;
                }
            }
        }

        if (stop_match){
            break;
        }
    }
    if (debug_mode){
        if (num_waterfill_objects_found == 0){
            cout << "None of the filters produced any waterfill objects. "
            << "Either the color filters are too restrictive, or the min_area threshold is too high." << endl;
        }
        cout << "============ End of match_template_by_waterfill ============" << endl;
    }
    return detected;
}

}


bool match_template_by_waterfill(
    Resolution input_resolution,
    const ImageViewRGB32& image,
    const ImageMatch::WaterfillTemplateMatcher& matcher,
    const std::vector<std::pair<uint32_t, uint32_t>>& filters,
    const std::pair<size_t, size_t>& area_thresholds,
    double rmsd_threshold,
    std::function<bool(WaterfillObject& object)> check_matched_object
){
    return match_template_by_waterfill_impl(
        input_resolution, image, matcher, nullptr,
        filters, area_thresholds, rmsd_threshold, 0,
        std::move(check_matched_object)
    );
}

bool match_template_masked_by_waterfill(
    Resolution input_resolution,
    const ImageViewRGB32& image,
    const ImageMatch::WaterfillTemplateMatcher& matcher,
    const ImageMatch::ExactImageMatcher& masked_matcher,
    const std::vector<std::pair<uint32_t, uint32_t>>& filters,
    const std::pair<size_t, size_t>& area_thresholds,
    double rmsd_threshold,
    double rmsd_masked_threshold,
    std::function<bool(WaterfillObject& object)> check_matched_object
){
    return match_template_by_waterfill_impl(
        input_resolution, image, matcher, &masked_matcher,
        filters, area_thresholds, rmsd_threshold, rmsd_masked_threshold,
        std::move(check_matched_object)
    );
}


void draw_matrix_on_image(
    const PackedBinaryMatrix& matrix,
    uint32_t color, ImageRGB32& image, size_t offset_x, size_t offset_y
){
    for (size_t x = 0; x < matrix.width(); x++){
        for (size_t y = 0; y < matrix.height(); y++){
            if (matrix.get(x, y)){
                image.pixel(offset_x + x, offset_y + y) = (uint32_t)color;
            }
        }
    }
}


void draw_object_on_image(
    const WaterfillObject& obj,
    const uint32_t& color, ImageRGB32& image, size_t offset_x, size_t offset_y
){
    for (size_t x = 0; x < obj.width(); x++){
        for (size_t y = 0; y < obj.height(); y++){
            if (obj.object->get(obj.min_x + x, obj.min_y + y)){
                image.pixel(offset_x + obj.min_x + x, offset_y + obj.min_y + y) = color;
                // cout << "Set color at " << offset_x + object.min_x + obj.min_x + x << ", " << offset_y + object.min_y + obj.min_y + y << endl;
            }
        }
    }
}




}
