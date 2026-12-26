/*  Pokemon Map Sprite Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <cmath>
#include <cfloat>
#include <functional>
#include <sstream>
#include <iomanip>
#include <array>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <numeric>
#include <iostream>
#include "Common/Compiler.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonFramework/ImageTypes/ImageHSV32.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageDiff.h"
#include "CommonFramework/Tools/DebugDumper.h"
#include "CommonTools/Resources/SpriteDatabase.h"
#include "CommonTools/Images/ImageFilter.h"
#include "Tests/ImageUnitTest.h"
#include "Tests/TestUtils.h"
#include "VideoGames/PokemonLA/Resources/PokemonLA_AvailablePokemon.h"
#include "VideoGames/PokemonLA/Inference/Objects/PokemonLA_MMOQuestionMarkDetector.h"
#include "PokemonLA_PokemonMapSpriteReader.h"

using std::cout;
using std::cerr;
using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLA{

namespace{

using FeatureType = double;
using FeatureVector = std::vector<FeatureType>;

using ImageMatch::ExactImageDictionaryMatcher;

// We set each sprite resolution to be 50 x 50 during image matching.
const size_t IMAGE_TEMPLATE_SIZE = 50;
// The amount of pixel offset allowed in color matching
const size_t IMAGE_COLOR_MATCH_EXTRA_SIDE_EXT = 2;

const size_t EXTENDED_IMAGE_SIZE = IMAGE_TEMPLATE_SIZE + IMAGE_COLOR_MATCH_EXTRA_SIDE_EXT * 2;

// Defined locally stored data for matching MMO sprites:
// Store data belonging to one sprite
struct PerSpriteMatchingData{
    
    FeatureVector feature;

    ImageStats rgb_stats;
    
    ImageHSV32 hsv_image;
    
    ImageRGB32 gradient_image;
};

using MMOSpriteMatchingMap = std::map<std::string, PerSpriteMatchingData>;

inline bool is_transparent(uint32_t g){
    return (g >> 24) < 128;
}


FeatureType feature_distance(const FeatureVector& a, const FeatureVector& b){
    if (a.size() != b.size()){
        cout << "Error, feature size mismatch " << a.size() << " " << b.size() << endl;
        throw std::runtime_error("feature size mismatch");
    }
    FeatureType sum = 0.0f;
    for (size_t i = 0; i < a.size(); i++){
        FeatureType d = a[i] - b[i];
        sum += d*d;
    }

    return sum;
}

std::string feature_to_str(const FeatureVector& a){
    std::ostringstream os;
    os << "[";
    for (size_t i = 0; i < a.size(); i++){
        if (i != 0){
            os << ", ";
        }
        os << a[i];
    }
    os << "]";
    return os.str();
}

void run_Sobel_gradient_filter(const ImageViewRGB32& image, std::function<void(size_t x, size_t y, int sum_x[3], int sum_y[3])> process_gradient){
    const size_t width = image.width();
    const size_t height = image.height();
    // Kernel for computing gradient along x axis
    const int kx[3][3] = {
        {-1, 0, 1},
        {-2, 0, 2},
        {-1, 0, 1},
    };
    // kernel for gradient along y axis
    const int ky[3][3] = {
        { 1,  2,  1},
        { 0,  0,  0},
        {-1, -2, -1},
    };
    const int ksz = 3; // kernel size
    if (width <= ksz || height <= ksz){
        return;
    }
    const size_t x_end = width - ksz + 1;
    const size_t y_end = height - ksz + 1;

    for (size_t y = 0; y < y_end; y++){
        for (size_t x = 0; x < x_end; x++){
            int sum_x[3] = {0, 0, 0};
            int sum_y[3] = {0, 0, 0};
            bool has_alpha_pixel = false;
            for (size_t sy = 0; sy < 3; sy++){
                for (size_t sx = 0; sx < 3; sx++){
                    uint32_t p = image.pixel(x + sx, y + sy);
                    int alpha = p >> 24;
                    if (alpha < 128){
                        // We don't compute gradient when there is a pixel in the kernel
                        // scope that is transparent
                        has_alpha_pixel = true;
                        break;
                    }
                    for (int ch = 0; ch < 3; ch++){ // rgb channel
                        int shift = ch * 8;
                        int c = (uint32_t(0xff) & p >> shift);

                        sum_x[ch] += c * kx[sy][sx];
                        sum_y[ch] += c * ky[sy][sx];
                    }
                }
                if (has_alpha_pixel){
                    break;
                }
            } // end of kernel operation
            if (has_alpha_pixel){
                continue;
            }

            process_gradient(x+1, y+1, sum_x, sum_y);
        }
    }
}

ImageRGB32 smooth_image(const ImageViewRGB32& image){
    // static int count = 0;
    // {
    //     image.save("./test_smooth_before_" + std::to_string(count) + ".png");
    // }

    ImageRGB32 result(image.width(), image.height());
    result.fill(0);

    const float filter[5] = {0.062f, 0.244f, 0.388f, 0.244f, 0.062f};

    size_t image_width = image.width();
    size_t image_height = image.height();
    for (size_t y = 0; y < image_height; y++){
        for (size_t x = 0; x < image_width; x++){
            float sum[3] = {0,0,0};
            float weights = 0.0;
            for (size_t i = 0; i < 5; i++){
                if (x + i < 2 || x + i >= image_width + 2){
                    continue;
                }
                size_t sx = x + i - 2;
            
                uint32_t p = image.pixel(sx, y);
                if (is_transparent(p)){
                    continue;
                }

                weights += filter[i];

                for (int ch = 0; ch < 3; ch++){
                    int shift = 16 - ch * 8;
                    int c = (uint32_t(0xff) & p >> shift);
                    sum[ch] += filter[i] * c;
                }
            }
            if (weights == 0){
                continue;
            }

            char c[3];
            for (int ch = 0; ch < 3; ch++){
                sum[ch] /= weights;
                int v = std::min(std::max(int(sum[ch] + 0.5f), 0), 255);
                c[ch] = (char)v;
            }
            result.pixel(x, y) = combine_rgb(c[0], c[1], c[2]);
        }
    }

    ImageRGB32 result2(image.width(), image.height());
    result2.fill(0);

    for (size_t y = 0; y < image_height; y++){
        for (size_t x = 0; x < image_width; x++){
            float sum[3] = {0,0,0};
            float weights = 0.0;
            for (size_t i = 0; i < 5; i++){
                if (y + i < 2 || y + i - 2 >= image_height){
                    continue;
                }
                size_t sy = y + i - 2;

                uint32_t p = result.pixel(x, sy);
                if (is_transparent(p)){
                    continue;
                }

                weights += filter[i];

                for (int ch = 0; ch < 3; ch++){
                    int shift = 16 - ch * 8;
                    int c = (uint32_t(0xff) & (p >> shift));
                    sum[ch] += filter[i] * c;
                }
            }
            if (weights == 0){
                continue;
            }

            char c[3];
            for (int ch = 0; ch < 3; ch++){
                sum[ch] /= weights;
                int v = std::min(std::max(int(sum[ch] + 0.5f), 0), 255);
                c[ch] = (char)v;
            }
            result2.pixel(x, y) = combine_rgb(c[0], c[1], c[2]);
        }
    }

    // {
    //     result_ref.save("./test_smooth_middle_" + std::to_string(count) + ".png");
    //     result_ref2.save("./test_smooth_after_" + std::to_string(count) + ".png");
    //     count++;
    // }
    // exit(0);

    return result2;
}


ImageRGB32 compute_image_gradient(const ImageViewRGB32& image){
    ImageRGB32 result(image.width(), image.height());
    result.fill(0);

    run_Sobel_gradient_filter(image, [&](size_t x, size_t y, int sum_x[3], int sum_y[3]){
        int gx = (sum_x[0] + sum_x[1] + sum_x[2] + 1) / 3;
        int gy = (sum_y[0] + sum_y[1] + sum_y[2] + 1) / 3;

        uint8_t gxc = (uint8_t)std::min(std::abs(gx), 255);
        uint8_t gyc = (uint8_t)std::min(std::abs(gy), 255);

        result.pixel(x, y) = combine_rgb(gxc, gyc, 0);
    });

    return result;
}

FeatureVector compute_gradient_histogram(const ImageViewRGB32& image){
    const int num_angle_divisions = 8;
    double division_angle = 2. * M_PI / num_angle_divisions;
    double inverse_division_angle = 1.0 / division_angle;

    std::array<int, num_angle_divisions> bin = {0};

    int num_grad = 0;

    run_Sobel_gradient_filter(image, [&](size_t x, size_t y, int sum_x[3], int sum_y[3]){
        int gx = sum_x[0] + sum_x[1] + sum_x[2];
        int gy = sum_y[0] + sum_y[1] + sum_y[2];
        if (gx*gx + gy*gy <= 2000){
            return;
        }
        num_grad++;

        // if (count == 0){
        //     // cout << "gxy " << sum_x[0] << " " << sum_x[1] << " " << sum_x[2] << ", " <<
        //     //  sum_y[0] << " " << sum_y[1] << " " << sum_y[2] << endl;
        //     int gxc = std::min(std::abs(gx), 255);
        //     int gyc = std::min(std::abs(gy), 255);

        //     output_image->setPixelColor(x, y, QColor(gxc, gyc, 0));
        // }

        double angle = std::atan2(gy, gx); // range in -pi, pi
        int bin_idx = int((angle + M_PI) * inverse_division_angle);
        // clamp bin to [0, 11]
        bin_idx = std::min(std::max(bin_idx, 0), num_angle_divisions-1);
        bin[bin_idx]++;
    });

    FeatureVector result(num_angle_divisions);
    for (size_t i = 0; i < num_angle_divisions; i++){
        result[i] = bin[i] / (FeatureType)num_grad;
    }

    return result;
}

} // end anonymous namespace

// Given a sprite image, return the average colors of its upper left, lower left and lower right quarters,
// divided by the mean of those 9 numbers. The division removes the overall brightness, which depends on
// the capture card: on a dim card, the average colors of a bright sprite like Snover are closer to those
// of a darker sprite like Graveler than to its own.
// `match_pokemon_map_sprite_feature()` compares these features to pick the candidate sprites.
FeatureVector compute_feature(const ImageViewRGB32& input_image){
    ImageRGB32 image = input_image.copy();
    size_t width = image.width();
    size_t height = image.height();

    // Set pixel outside the sprite circle to transparent:
    double r = (width + height) / 4.0;
    double center_x  = (width-1) / 2.0f;
    double center_y = (height-1) / 2.0f;
    double r2 = r * r;
    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            if ((x-center_x)*(x-center_x) + (y-center_y)*(y-center_y) >= r2){
                image.pixel(x, y) = 0;
            }
        }
    }    

    // Divide the image into 4 areas, compute average color on each.
    // Note: we skip the upper right area because that area may overlap with
    // the berry or star (bonus wave) symbol.
    const int num_divisions = 2;
    const double portion = 1.0 / (double)num_divisions;
    FeatureVector result;
    for (int i = 0; i < num_divisions; i++){
        for (int j = 0; j < num_divisions; j++){
            if (i == 1 && j == 0){
                continue; // skip the berry / bonus wave overlapping area
            }
            ImageFloatBox box{i*portion, j*portion, portion, portion};
            auto sub_image = extract_box_reference(image, box);

            ImageStats stats = image_stats(sub_image);

            result.push_back(stats.average.r);
            result.push_back(stats.average.g);
            result.push_back(stats.average.b);
        }
    }

    const FeatureType mean = std::accumulate(result.begin(), result.end(), FeatureType(0)) / (FeatureType)result.size();
    if (mean > 0){  // The mean is 0 on an all-black image.
        for (FeatureType& value : result){
            value /= mean;
        }
    }

    return result;
}

void load_and_visit_MMO_sprite(std::function<void(const std::string& slug, const ImageViewRGB32& sprite)> visit_sprit){
    static const SpriteDatabase database("PokemonLA/MMOSprites.png", "PokemonLA/MMOSprites.json");
    for (const auto& item : database){
        // cout << "sprite " << count << endl;
        const std::string& slug = item.first;
        const auto& sprite = item.second.sprite;
        if (sprite.width() != 128 || sprite.height() != 128){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Wrong size of Loaded MMO Sprite sprite: " + slug);
        }
        visit_sprit(slug, item.second.sprite.sub_image(12, 12, 104, 104).scale_to(50, 50));
    }
}

MMOSpriteMatchingMap build_MMO_sprite_matching_data(){

    MMOSpriteMatchingMap sprite_map;

    load_and_visit_MMO_sprite([&](const std::string& slug, const ImageViewRGB32& sprite){

        PerSpriteMatchingData per_sprite_data;

        per_sprite_data.rgb_stats = image_stats(sprite);
        per_sprite_data.hsv_image = ImageHSV32(sprite);

        ImageRGB32 smoothed_sprite = smooth_image(sprite);
        per_sprite_data.gradient_image = compute_image_gradient(smoothed_sprite);
        per_sprite_data.feature = compute_feature(smoothed_sprite);

        sprite_map.emplace(slug, std::move(per_sprite_data));
    });

    return sprite_map;
}

const MMOSpriteMatchingMap& MMO_SPRITE_MATCHING_DATA(){
    const static auto& sprite_matching_data = build_MMO_sprite_matching_data();

    return sprite_matching_data;
}


std::multimap<double, std::string> match_pokemon_map_sprite_feature(const ImageViewRGB32& image, MapRegion region){
    const FeatureVector& image_feature = compute_feature(image);

    const MMOSpriteMatchingMap& sprite_map = MMO_SPRITE_MATCHING_DATA();

    const std::array<std::vector<std::string>, 5>& region_available_sprites = MMO_FIRST_WAVE_REGION_SPRITE_SLUGS();
    int region_index = 0;
    switch(region){
    case MapRegion::FIELDLANDS:
        region_index = 0;
        break;
    case MapRegion::MIRELANDS:
        region_index = 1;
        break;
    case MapRegion::COASTLANDS:
        region_index = 2;
        break;
    case MapRegion::HIGHLANDS:
        region_index = 3;
        break;
    case MapRegion::ICELANDS:
        region_index = 4;
        break;
    default:
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Invalid region.");
//        return {};
    }

    // cout << "input image feature: " << feature_to_str(image_feature) << endl;

    // FeatureType closest_dist = FLT_MAX;
    // std::string closest_slug = "";

    std::multimap<double, std::string> result;

    for (const auto& slug : region_available_sprites[region_index]){
        auto it = sprite_map.find(slug);
        if (it == sprite_map.end()){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Inconsistent sprite slug definitions in resource: " + slug);
        }

        const FeatureVector& feature = it->second.feature;
        const FeatureType dist = feature_distance(image_feature, feature);
        result.emplace(dist, slug);
    }

    // cout << "Closest feature distance " << closest_dist << ", slug " << closest_slug << endl;
    // cout << feature_to_str(features.find(closest_slug)->second) << endl;

    return result;
}


ImageHSV32 compute_MMO_sprite_color_hsv(const ImageViewRGB32& image_rgb){
    // Convert the image to HSV during ImageHSV32 class construction
    ImageHSV32 result = [&](){
        if (image_rgb.width() == EXTENDED_IMAGE_SIZE || image_rgb.height() == EXTENDED_IMAGE_SIZE){
            return ImageHSV32(image_rgb);
        }
        // First scale the image
        return ImageHSV32(image_rgb.scale_to(EXTENDED_IMAGE_SIZE, EXTENDED_IMAGE_SIZE));
    }();
    
    const size_t width = result.width();
    const size_t height = result.height();
    
    // Set all the pixels outside the sprite area transparent to avoid matching the template to background colors.
    double r = (width + height) / 4.0;
    double center_x  = (width-1) / 2.0f;
    double center_y = (height-1) / 2.0f;
    // -r/12 to remove some boundary areas
    double dist2_th = (r - r/12) * (r - r/12);
    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            if ((x-center_x)*(x-center_x) + (y-center_y)*(y-center_y) >= dist2_th){
                // color outside of the sprite circle is set to zero transparency
                result.pixel(x, y) = uint32_t(0);
            }
            // else if (x > center_x && y < center_y){
            //     // Upper-right part of the sprite is set to zero transparency to avoid matching the 
            //     // berry or star symbol
            //     result.pixel(x, y) = uint32_t(0);
            // }
        }
    }
    return result;
}


// For a sprite on the screenshot, create gradient image of it
ImageRGB32 compute_MMO_sprite_gradient(const ImageViewRGB32& image){

    ImageRGB32 result = [&](){
        if (image.width() == IMAGE_TEMPLATE_SIZE || image.height() == IMAGE_TEMPLATE_SIZE){
            return smooth_image(image);
        }
        // First scale the image
        return smooth_image(image.scale_to(IMAGE_TEMPLATE_SIZE, IMAGE_TEMPLATE_SIZE));
    }();
    result = compute_image_gradient(result);
    
    size_t width = image.width();
    size_t height = image.height();
    if (width == 0 || height == 0){
        return result;
    }

    // Remove gradients outside of the image area
    double r = (width + height) / 4.0;
    double center_x  = (width-1) / 2.0f;
    double center_y = (height-1) / 2.0f;
    // -r/8 to remove some boundary areas
    double dist2_th = (r - r/8) * (r - r/8);
    for (size_t y = 0; y < height; y++){
        for (size_t x = 0; x < width; x++){
            if ((x-center_x)*(x-center_x) + (y-center_y)*(y-center_y) >= dist2_th){
                // gradients outside of the sprite circle is set to zero
                result.pixel(x, y) = combine_argb(0,0,0,0);
            }
            // else if (x > center_x && y < center_y){
            //     // Upper-right part of the sprite is set to zero transparency to avoid matching the 
            //     // berry or star symbol
            //     result.pixel(x, y) = uint32_t(0);
            // }
        }
    }
    return result;
}











double compute_MMO_sprite_gradient_distance(const ImageViewRGB32& gradient_template, const ImageViewRGB32& gradient){
    int tempt_width = (int)gradient_template.width();
    int tempt_height = (int)gradient_template.height();

    double score = 0.0f;
    int max_offset = 2;

    auto compute_pixel_dist = [](uint32_t t_g, uint32_t g){
        int gx = uint32_t(0xff) & (g >> 16);
        int gy = uint32_t(0xff) & (g >> 8);
        int t_gx = uint32_t(0xff) & (t_g >> 16);
        int t_gy = uint32_t(0xff) & (t_g >> 8);
        double pixel_score = std::max(t_gx, gx) * (gx - t_gx) * (gx - t_gx) + std::max(t_gy, gy) * (gy - t_gy) * (gy - t_gy);
        pixel_score /= 255;
        return pixel_score;
    };


// #define USE_IMAGE_LEVEL_TRANSLATION
// #define USE_PIXEL_LEVEL_TRANSLATION
#define USE_BLOCK_LEVEL_TRANSLATION

#ifdef USE_IMAGE_LEVEL_TRANSLATION
    score = FLT_MAX;
    for (int oy = -max_offset; oy <= max_offset; oy++){ // offset_y
        for (int ox = -max_offset; ox <= max_offset; ox++){ // offset_x

            float match_score = 0.0;
            int num_gradients = 0;
            for (size_t y = 0; y < gradient.height(); y++){
                for (size_t x = 0; x < gradient.width(); x++){
                    uint32_t g = gradient.pixel(x, y);
                    if (is_transparent(g)){
                        continue;
                    }
                    int my = (int)(y + oy); // moved y
                    int mx = (int)(x + ox); // moved x
                    if (mx < 0 || mx >= tempt_width || my < 0 || my >= tempt_height){
                        continue;
                    }

                    uint32_t t_g = gradient_template.pixel(mx, my);
                    if (is_transparent(t_g)){
                        continue;
                    }

                    num_gradients++;

                    float pixel_score = compute_pixel_dist(t_g, g);
                    match_score += pixel_score;

                    // output.setPixelColor(x, y, QColor(
                    //     std::min((int)std::sqrt(gx*gx+gy*gy),255),
                    //     std::min((int)std::sqrt(t_gx*t_gx+t_gy*t_gy), 255),
                    //     0
                    // ));
                }
            }

            match_score = std::sqrt(match_score / num_gradients);
            if (match_score < score){
                score = match_score;
            }
        }
    }
    score = std::sqrt(score);
#endif

#ifdef USE_PIXEL_LEVEL_TRANSLATION
    score = 0;
    int num_gradients = 0;
    for (size_t y = 0; y < gradient.height(); y++){
        for (size_t x = 0; x < gradient.width(); x++){
            uint32_t g = gradient.pixel(x, y);
            uint32_t gx = uint32_t(0xff) & (g >> 16);
            uint32_t gy = uint32_t(0xff) & (g >> 8);
            uint32_t alpha = g >> 24;
            if (alpha < 128){
                continue;
            }

            float min_pixel_score = FLT_MAX;
            for (int oy = -max_offset; oy <= max_offset; oy++){ // offset_y
                for (int ox = -max_offset; ox <= max_offset; ox++){ // offset_x
                    int my = (int)(y + oy); // moved y
                    int mx = (int)(x + ox); // moved x
                    if (mx < 0 || mx >= tempt_width || my < 0 || my >= tempt_height){
                        continue;
                    }
                    // int dist_x = std::abs(ox);
                    // int dist_y = std::abs(oy);
                    // int dist2 = dist_x * dist_x + dist_y * dist_y;
                    uint32_t t_g = scaled_template.pixel(mx, my);
                    uint32_t t_a = t_g >> 24;
                    if (t_a < 128){
                        continue;
                    }

                    uint32_t t_gx = uint32_t(0xff) & (t_g >> 16);
                    uint32_t t_gy = uint32_t(0xff) & (t_g >> 8);
                    float pixel_score = std::max(t_gx, gx) * (gx - t_gx) * (gx - t_gx) + std::max(t_gy, gy) * (gy - t_gy) * (gy - t_gy);
                    pixel_score /= 255;
                    if (pixel_score < min_pixel_score){
                        min_pixel_score = pixel_score;
                    }

                    if (ox == 0 && oy == 0){
                        output.setPixelColor(x, y, QColor(
                            std::min((int)std::sqrt(gx*gx+gy*gy),255),
                            std::min((int)std::sqrt(t_gx*t_gx+t_gy*t_gy), 255),
                            0
                        ));
                    }
                }
            } // end offset

            if (min_pixel_score < FLT_MAX){
                score += min_pixel_score;
                num_gradients++;
            }
        }
    }
    score = std::sqrt(score / num_gradients);
#endif

#ifdef USE_BLOCK_LEVEL_TRANSLATION
    int block_radius = 5;

    score = 0;
    int num_gradients = 0;

    for (int y = 0; y < (int)gradient.height(); y++){
        for (int x = 0; x < (int)gradient.width(); x++){
            uint32_t g = gradient.pixel(x, y);
            if (is_transparent(g)){
                continue;
            }

            double min_block_score = FLT_MAX;
            for (int oy = -max_offset; oy <= max_offset; oy++){ // offset_y
                for (int ox = -max_offset; ox <= max_offset; ox++){ // offset_x

                    double block_score = 0.0;
                    int block_size = 0;
                    for (int by = y - block_radius; by <= y + block_radius; by++){
                        for (int bx = x - block_radius; bx <= x + block_radius; bx++){
                            if (bx < 0 || bx >= (int)gradient.width() || by < 0 || by >= (int)gradient.height()){
                                continue;
                            }

                            uint32_t bg = gradient.pixel(bx, by);
                            if (is_transparent(bg)){
                                continue;
                            }

                            int ty = by + oy; // template y
                            int tx = bx + ox; // template x
                            if (tx < 0 || tx >= tempt_width || ty < 0 || ty >= tempt_height){
                                continue;
                            }
                            uint32_t t_bg = gradient_template.pixel(tx, ty);
                            if (is_transparent(t_bg)){
                                continue;
                            }

                            block_score += compute_pixel_dist(t_bg, bg);
                            block_size++;
                        }
                    }
                    block_score = block_score / block_size;
                    min_block_score = std::min(min_block_score, block_score);
                }
            } // end offset

            if (min_block_score < FLT_MAX){
                score += min_block_score;
                num_gradients++;
            }
        }
    }
    score = std::sqrt(score / num_gradients);
#endif

    return score;
}

// Given two HSV colors, return their squared distance.
// The hue difference counts in proportion to the lower saturation of the two colors. The hue of a nearly
// white or gray pixel is mostly noise: a small color shift of the capture card can turn it from yellow
// to blue.
double compute_hsv_dist2(uint32_t template_color, uint32_t color){
    int t_h = (uint32_t(0xff) & (template_color >> 16));
    int t_s = (uint32_t(0xff) & (template_color >> 8));
    int t_v = (uint32_t(0xff) & template_color);

    int h = (uint32_t(0xff) & (color >> 16));
    int s = (uint32_t(0xff) & (color >> 8));
    int v = (uint32_t(0xff) & color);

    int h_dif = std::abs(t_h - h);
    if (h_dif > 255 - h_dif){
        h_dif = 256 - h_dif;
    }

    const double hue_weight = std::min(t_s, s) / 255.0;

    return hue_weight * h_dif * h_dif + (t_s - s) * (t_s - s) + 0.5 * (t_v - v) * (t_v - v);
}

double compute_MMO_sprite_hsv_distance(const ImageViewHSV32& image_template, const ImageViewHSV32& query_image){
    size_t tempt_width = image_template.width();
    size_t tempt_height = image_template.height();

    // cout << tempt_width << " " << tempt_height << " " << query_image.width() << " " << query_image.height() << endl;
    double score = 0.0;
    int num_pixels = 0;
    for (size_t y = 0; y < query_image.height(); y++){
        for (size_t x = 0; x < query_image.width(); x++){
            uint32_t p = query_image.pixel(x, y);
            if (is_transparent(p)){
                // cout << "Skip query pixel " << x << " " << y << endl;
                continue;
            }
            if (x >= tempt_width || y >= tempt_height){
                continue;
            }

            uint32_t t_p = image_template.pixel(x, y);
            if (is_transparent(t_p)){
                // cout << "Skip template pixel " << x << " " << y << endl;
                continue;
            }

            num_pixels++;

            double pixel_score = compute_hsv_dist2(t_p, p);
            score += pixel_score;
        }
    }

    score = std::sqrt(score / num_pixels);
    // cout << "score " << score << " " << num_pixels << endl;
    // exit(0);
    return score;
}


MapSpriteMatchResult match_sprite_on_map(Logger& logger, const ImageViewRGB32& screen, const ImagePixelBox& box, MapRegion region, bool debug_mode){
    const static auto& sprite_map = MMO_SPRITE_MATCHING_DATA();

    auto save_debug_image_if_required = [&](const MapSpriteMatchResult& result){
        if (debug_mode == false){
            return;
        }
        const std::string debug_path = std::string("PokemonLA/PokemonMapSpriteReader/") + std::string(WILD_REGION_SHORT_NAMES[(int)region-2])
             + "/" + result.slug;

        dump_debug_image(logger, debug_path, result.slug, extract_box_reference(screen, box.expand_as(5)));
    };

    // configs for the algorithm:
    const size_t num_feature_candidates = 10;
    const double color_difference_threshold = 15.0;
    const double gradient_confidence_threshold = 2.0;
    const double color_to_gradient_confidence_scale = 2.0;

    MapSpriteMatchResult result;
    logger.log("Start map MMO sprite matching:", LogLevel::Debug);

    // This map has the match score for all sprites.
    // This map must be not empty for subsequent computation.
    const auto& feature_map = match_pokemon_map_sprite_feature(extract_box_reference(screen, box), region);
    
    for (const auto& p : feature_map){
        result.candidates.push_back(p.second);
        if (result.candidates.size() >= num_feature_candidates){
            break;
        }
    }

    {
        std::ostringstream os;
        os << "  Candidates: ";
        for (size_t i = 0; i < result.candidates.size(); i++){
            if (i > 0){
                os << ", ";
            }
            os << result.candidates[i];
        }
        logger.log(os.str(), LogLevel::Debug);
    }

    // Should not happen if we correctly loads the sprite data.
    if (result.candidates.size() == 0){
        return result;
    }

    logger.log("Color matching...", LogLevel::Debug);
    {
        const ImagePixelBox expanded_box = box.expand_as(2);
        const ImageHSV32 sprite_hsv = compute_MMO_sprite_color_hsv(extract_box_reference(screen, expanded_box));
        
        for (const auto& slug: result.candidates){
            const ImageHSV32& candidate_template = sprite_map.find(slug)->second.hsv_image;
            double score = FLT_MAX;
            for (size_t ox = 0; ox <= 4; ox++){
                for (size_t oy = 0; oy <= 4; oy++){
                    ImagePixelBox shifted_box(ox, oy, box.width(), box.height());
                    double match_score = compute_MMO_sprite_hsv_distance(
                        candidate_template,
                        extract_box_reference(sprite_hsv, shifted_box)
                    );
                    score = std::min(match_score, score);
                }
            }

            result.color_match_results.emplace(score, slug);
        }
    }

    // Build a map from sprite to their color score and output scores for debugging
    std::map<std::string, double> color_match_sprite_scores;
    int result_count = 0;
    for (const auto& p : result.color_match_results){
        const auto& slug = p.second;
        color_match_sprite_scores.emplace(slug, p.first);
        if (result_count < 5){
            const auto& stats = sprite_map.find(slug)->second.rgb_stats;
            std::ostringstream os;
            os << p.first << " - " << slug << " " << stats.stddev.sum();
            logger.log(os.str(), LogLevel::Debug);
        }
        if (result_count == 5){
            size_t num_rest_results = result.color_match_results.size() - 5;
            std::ostringstream os;
            os << "Skip " << num_rest_results << " more result" << (num_rest_results > 1 ? "s" : "");
            logger.log(os.str(), LogLevel::Debug);
        }
        
        result_count++;
    }

    auto color_top = result.color_match_results.begin();
    const std::string& color_top_slug = color_top->second;
    auto color_second = color_top;
    color_second++;

    result.slug = color_top_slug;
    result.color_score = color_top->first;

    if (color_second == result.color_match_results.end()){
        // we only have one color match result.
        result.color_lead = DBL_MAX;
        logger.log("Single color match result: " + color_top_slug, LogLevel::Debug);
        save_debug_image_if_required(result);
        return result;
    }

    // We have some sprites which have closer scores to the top color match:
    // Find the difference between the top and second match score
    result.color_lead = color_second->first - result.color_score;
    {
        std::ostringstream os;
        os << "Top color score: " << result.color_score << " diff to second: " << result.color_lead;
        logger.log(os.str(), LogLevel::Debug);
    }

    if (result.color_lead >= color_difference_threshold){
        logger.log("Color difference large enough. Good match: " + result.slug, LogLevel::Debug);
        result.second_slug = color_second->second;
        save_debug_image_if_required(result);
        return result;
    }

    logger.log("Gradient matching...", LogLevel::Debug);
    ImageRGB32 gradient_image = compute_MMO_sprite_gradient(extract_box_reference(screen, box));
    
    // std::ostringstream os;
    // os << "test_sprite_gradient" << count << "_" << std::setfill('0') << std::setw(2) << i << ".png";
    // std::string sprite_filename = os.str();
    // gradient_image.save(sprite_filename);

    for (const auto& p : result.color_match_results){
        const auto& slug = p.second;
        ImageViewRGB32 template_gradient = sprite_map.find(slug)->second.gradient_image;
        double score = compute_MMO_sprite_gradient_distance(template_gradient, gradient_image);
        result.gradient_match_results.emplace(score, slug);
    }

    result_count = 0;
    for (const auto& p : result.gradient_match_results){
        if (result_count == 5){
            size_t num_rest_results = result.gradient_match_results.size() - 5;
            std::ostringstream os;
            os << "Skip " << num_rest_results << " more result" << (num_rest_results > 1 ? "s" : "");
            logger.log(os.str(), LogLevel::Debug);
            break;
        }
        std::ostringstream os;
        os << p.first << " - " << p.second;
        logger.log(os.str(), LogLevel::Debug);
        result_count++;
    }

    // In case the gradient match is not confident, rely again on the color match:
    auto gradient_top = result.gradient_match_results.begin();
    const auto& gradient_top_slug = gradient_top->second;
    auto gradient_second = gradient_top;
    gradient_second++;
    const auto& gradient_second_slug = gradient_second->second;

    result.slug = gradient_top_slug;
    result.gradient_score = gradient_top->first;
    result.gradient_lead = gradient_second->first - gradient_top->first;
    result.second_slug = gradient_second_slug;

    {
        std::ostringstream os;
        os << "Top gradient score: " << result.gradient_score << " diff to second: " << result.gradient_lead;
        logger.log(os.str(), LogLevel::Debug);
    }

    if (result.gradient_lead >= gradient_confidence_threshold){
        logger.log("Gradient difference large enough. Good match: " + result.slug, LogLevel::Debug);
        save_debug_image_if_required(result);
        return result;
    }

    // The diff between top and second gradient match is close
    // Let's check their color score:
    result.graident_top_color_score = color_match_sprite_scores[gradient_top_slug];
    result.gradient_second_color_score = color_match_sprite_scores[gradient_second_slug];
    double color_diff = result.gradient_second_color_score - result.graident_top_color_score;

    {
        std::ostringstream os;
        os << "Gradient difference not large enough. Check color difference: " << 
            result.graident_top_color_score << " vs " << result.gradient_second_color_score << ", diff: " <<
            color_diff;
        logger.log(os.str(), LogLevel::Debug);
    }
    
    // If color score is more confident in telling those two sprites apart
    if (std::fabs(color_diff) > result.gradient_lead * color_to_gradient_confidence_scale){ 
        if (color_diff < 0){ // second gradient sprite is better in color matching than the first gradient sprite:
            result.pick_gradient_second = true;
            std::swap(result.slug, result.second_slug);
            logger.log("Switch to more confident color result: " + result.slug, LogLevel::Debug);
        }
    }else{
        logger.log("Low confidence match: " + result.slug, LogLevel::Debug);
    }

    save_debug_image_if_required(result);
    return result;
}





namespace {

//  Match each MMO question mark found in a test image to a target location, for `Test_MMOSpriteMatcher`.
//  Use a greedy strategy to match each `detected_boxes` center to the closest 2D coordinates in `targets`.
//  `detected_boxes`: the question marks found by the tested detector.
//  `targets`: the golden sprites, each with a 2D coordinate.
//  Return a vector the size of `detected_boxes`: maps: detected box -> the matched index in `targets`,
//  or SIZE_MAX if it matched none.
std::vector<size_t> match_MMO_boxes_to_test_targets(
    size_t image_width, size_t image_height,
    const std::vector<ImagePixelBox>& detected_boxes,
    const std::vector<SlugWith2DCoordinate>& targets
){
    struct Candidate{
        double dist_sqr;
        size_t box;
        size_t target;
    };
    std::vector<Candidate> candidates;
    const double match_dist_threshold = std::min(image_width, image_height) / 10.0;
    const double match_dist_sqr_threshold = match_dist_threshold * match_dist_threshold;
    for (size_t i = 0; i < detected_boxes.size(); i++){
        const ImagePixelBox& box = detected_boxes[i];
        const double box_x = (double)box.center_x();
        const double box_y = (double)box.center_y();
        for (size_t j = 0; j < targets.size(); j++){
            const double target_x = targets[j].x * (double)image_width;
            const double target_y = targets[j].y * (double)image_height;

            const double dx = target_x - box_x;
            const double dy = target_y - box_y;
            const double d2 = dx * dx + dy * dy;
            if (d2 <= match_dist_sqr_threshold){
                candidates.push_back({d2, i, j});
            }
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b){
        return a.dist_sqr < b.dist_sqr;
    });

    // Greedy matching based on the shortest distance
    std::vector<size_t> matched_target_index(detected_boxes.size(), SIZE_MAX);
    std::vector<bool> target_matched(targets.size(), false);
    for (const Candidate& candidate : candidates){
        if (matched_target_index[candidate.box] != SIZE_MAX || target_matched[candidate.target]){
            continue;
        }
        matched_target_index[candidate.box] = candidate.target;
        target_matched[candidate.target] = true;
    }
    return matched_target_index;
}

}


class Test_MMOSpriteMatcher : public ImageUnitTest{
public:
    Test_MMOSpriteMatcher(
        const std::string& image
    )
        : ImageUnitTest("PokemonLA::MMOSpriteMatcher - " + image, {image, revealed_image_path(image)})
    {}

    //  The test image with the MMO sprites revealed: the same file name with a leading "_", e.g.
    //  ".../Mirelands/_MMO_Region_Mirelands_07.png" for ".../Mirelands/MMO_Region_Mirelands_07.png".
    //  It is the second test image, so the distortion runs re-color it along with the first one.
    static std::string revealed_image_path(const std::string& image){
        const Filesystem::Path image_path(image);
        return (image_path.parent_path() / Filesystem::Path("_" + image_path.filename().string())).string();
    }

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        const Filesystem::Path image_path(UNIT_TEST_RESOURCE_PATH() + image_paths()[0]);
        const Filesystem::Path parent_dir = image_path.parent_path();

        const std::string base_name = image_path.stem().string();

        const std::vector<std::string> filename_words = parse_words(base_name);
        MapRegion region = MapRegion::NONE;
        for (const std::string& word : filename_words){
            if (word == "Fieldlands"){
                region = MapRegion::FIELDLANDS;
                break;
            }else if (word == "Mirelands"){
                region = MapRegion::MIRELANDS;
                break;
            }else if (word == "Coastlands"){
                region = MapRegion::COASTLANDS;
                break;
            }else if (word == "Highlands"){
                region = MapRegion::HIGHLANDS;
                break;
            }else if (word == "Icelands"){
                region = MapRegion::ICELANDS;
                break;
            }
        }
        if (region == MapRegion::NONE){
            return "Error: the file name should contain a region name (e.g. \"Fieldlands\"): " + image_paths()[0];
        }

        const std::string mmo_revealed_txt_path = (parent_dir / Filesystem::Path("_" + base_name + ".txt")).string();

        const ImageRGB32& question_mark_image = images[0];
        const ImageRGB32& sprite_image = images[1];

        if (!question_mark_image){
            cerr << "Error: cannot load MMO question mark image file " << image_paths()[0] << endl;
            return "Error: cannot load MMO question mark image file " + image_paths()[0];
        }
        if (!sprite_image){
            cerr << "Error: cannot load MMO revealed sprites image file " << image_paths()[1] << endl;
            return "Error: cannot load MMO revealed sprites image file " + image_paths()[1];
        }

        //  Find target sprite slugs and their locations on image from the golden file.
        //  Each line is "<slug> <x> <y>", e.g. "psyduck 0.6276 0.4426": the center of the question mark,
        //  relative to the image size.
        std::vector<SlugWith2DCoordinate> target_sprites;
        if (!load_slug_list_with_2d_coordinates(mmo_revealed_txt_path, target_sprites)){
            return "Error: cannot load the golden sprite list " + mmo_revealed_txt_path;
        }

        //  A slug can end with "?", e.g. "psyduck? 0.5307 0.6389". This means it is an optional target:
        //  the question mark is partly covered by another map icon, like a satchel or a flag.
        //  The detector may or may not find it. So the test should handle both cases.
        std::vector<bool> target_is_optional(target_sprites.size(), false);
        for (size_t i = 0; i < target_sprites.size(); i++){
            std::string& slug = target_sprites[i].slug;
            if (slug.size() > 1 && slug.back() == '?'){
                slug.pop_back();  // remove '?'
                target_is_optional[i] = true;
            }
        }

        auto point_to_str = [](double x, double y) -> std::string{
            std::ostringstream os;
            os << std::fixed << std::setprecision(4) << x << " " << y;
            return os.str();
        };
        //  The center of `box` relative to the size of the question mark image, e.g. "0.6276 0.4426".
        const double image_width = (double)question_mark_image.width();
        const double image_height = (double)question_mark_image.height();
        auto box_center_to_str = [&](const ImagePixelBox& box){
            return point_to_str((double)box.center_x() / image_width, (double)box.center_y() / image_height);
        };

        MMOQuestionMarkDetector detector(logger);

        std::vector<ImagePixelBox> quest_results = detector.detect_MMOs_on_region_map(question_mark_image);
        std::sort(quest_results.begin(), quest_results.end(), [](const ImagePixelBox& a, const ImagePixelBox& b) -> bool {
            if (a.center_y() < b.center_y()){
                return true;
            }
            if (a.center_y() > b.center_y()){
                return false;
            }
            return a.center_x() < b.center_x();
        });

        //  e.g. "- 0.6276 0.4426": the box center relative to the image size, as in the golden file.
        std::string detected_str = "Detect MMO question marks at:";
        for (const auto& box : quest_results){
            detected_str += "\n- " + box_center_to_str(box);
        }
        logger.log(detected_str, LogLevel::Debug);

        //  matched_target_index[i]: quest result i -> the index in `target_sprites` that matches this found question mark.
        //  SIZE_MAX if it matches none.
        const std::vector<size_t> matched_target_index = match_MMO_boxes_to_test_targets(
            question_mark_image.width(), question_mark_image.height(),
            quest_results, target_sprites
        );
        std::string target_sprite_match_error_msg;
        std::vector<bool> target_found(target_sprites.size(), false);
        for (size_t i = 0; i < quest_results.size(); i++){
            if (matched_target_index[i] == SIZE_MAX){
                target_sprite_match_error_msg += "Extra question mark at " + box_center_to_str(quest_results[i]) + ". ";
            }else{
                target_found[matched_target_index[i]] = true;
            }
        }
        for (size_t t = 0; t < target_sprites.size(); t++){
            if (target_found[t]){
                continue;
            }
            // target is not found:
            if (target_is_optional[t]){
                logger.log(
                    "Optional question mark of " + target_sprites[t].slug + " at " +
                    point_to_str(target_sprites[t].x, target_sprites[t].y) + " is not found.",
                    LogLevel::Debug
                );
                continue;
            }
            target_sprite_match_error_msg += "Missed question mark of " + target_sprites[t].slug + " at " +
                point_to_str(target_sprites[t].x, target_sprites[t].y) + ". ";
        }
        if (!target_sprite_match_error_msg.empty()){
            cerr << "Error: " << target_sprite_match_error_msg << endl;
        }

//  Define to save the found question mark boxes drawn on both test images, to debug a failure.
// #define _SAVE_MMO_DEBUG_IMAGES
#ifdef _SAVE_MMO_DEBUG_IMAGES
        static int count = 0;
        ImageRGB32 output_sprite = sprite_image.copy();
        ImageRGB32 output_quest = question_mark_image.copy();
#endif
        std::vector<ImagePixelBox> new_boxes;
        for (size_t i = 0; i < quest_results.size(); i++){
            auto box = quest_results[i];
#ifdef _SAVE_MMO_DEBUG_IMAGES
            draw_box(output_quest, box, combine_rgb(255, 0, 0));
            draw_box(output_sprite, box, combine_rgb(255, 0, 0));
#endif

            pxint_t radius = (pxint_t)((box.width() + box.height()) / 4 + 0.5);
            pxint_t center_x = (pxint_t)box.center_x();
            pxint_t center_y = (pxint_t)box.center_y();
            auto new_box = ImagePixelBox(center_x - radius, center_y - radius, center_x + radius, center_y + radius);
            new_boxes.push_back(new_box);
        }
#ifdef _SAVE_MMO_DEBUG_IMAGES
        output_quest.save("test_MMO_question_mark_detection_" + std::to_string(count) + ".png");
        output_sprite.save("test_sprite_detection_" + std::to_string(count) + ".png");
        count++;
#endif

        size_t success_count = 0;
        //  Each wrong sprite match, e.g. "Read haunter instead of gastly at 0.6276 0.4426. "
        //  It goes into the failure message, since the per-match log lines are at `LogLevel::Debug`.
        std::string wrong_match_msg;
        for (size_t i = 0; i < quest_results.size(); i++){
            if (matched_target_index[i] == SIZE_MAX){
                continue;   //  An extra question mark, already in `target_sprite_match_error_msg`.
            }
            const std::string& target_slug = target_sprites[matched_target_index[i]].slug;
            logger.log(
                "--------------------------------------------------------------------\n" +
                std::to_string(i) + ": Target slug: " + target_slug,
                LogLevel::Debug
            );

            bool debug_mode = false;
            auto result = match_sprite_on_map(logger, sprite_image, new_boxes[i], region, debug_mode);
            if (result.slug == target_slug){
                success_count++;
                logger.log("Match SUCCESS", LogLevel::Debug);
            }else{
                logger.log("Match FAILURE", LogLevel::Debug);
                wrong_match_msg += "Read " + result.slug + " instead of " + target_slug +
                    " at " + box_center_to_str(quest_results[i]) + ". ";
            }
        }

        if (success_count != quest_results.size() || !target_sprite_match_error_msg.empty()){
            const std::string failure = target_sprite_match_error_msg + wrong_match_msg +
                "FAILURE: " + std::to_string(quest_results.size() - success_count) + "/" + std::to_string(quest_results.size());
            cout << failure << endl;
            return failure;
        }

        logger.log("ALL SUCCESS", LogLevel::Debug);
        return true;
    };
};







void add_tests_PokemonMapSpriteReader(UnitTestDatabase& database){
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Coastlands/MMO_Region_Coastlands_01.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Coastlands/MMO_Region_Coastlands_02.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Coastlands/MMO_Region_Coastlands_03.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Coastlands/MMO_Region_Coastlands_04.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Coastlands/MMO_Region_Coastlands_05.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Coastlands/MMO_Region_Coastlands_06.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_01.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_02.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_03.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_04.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_05.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_06.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_07.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_08.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_09.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Fieldlands/MMO_Region_Fieldlands_10.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_01.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_02.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_03.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_04.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_05.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_06.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_07.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_08.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_09.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_10.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_11.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Highlands/MMO_Region_Highlands_12.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_01.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_02.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_03.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_04.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_05.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_06.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_07.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_08.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_09.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Icelands/MMO_Region_Icelands_10.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_01.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_02.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_03.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_04.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_05.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_06.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_07.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_08.png");
    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/macOS_bright/Mirelands/MMO_Region_Mirelands_09.png");

    database.add<Test_MMOSpriteMatcher>("PokemonLA/MMOSpriteMatcher/WinShadowCast/MMO_Region_Fieldlands.png");

}







}
}
}
