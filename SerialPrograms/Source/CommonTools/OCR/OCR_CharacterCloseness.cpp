/*  Character Closeness
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Overview:
 *    1. `make_blurred_image()` blurs and shrinks each character image.
 *    2. `calculate_iou()` scores a pair of blurred images.
 *    3. `find_close_characters()` scores all the pairs and keeps the close ones.
 */

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Strings/Unicode.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "OCR_CharacterCloseness.h"

namespace PokemonAutomation{
namespace OCR{

namespace{


//  Standard deviation of the Gaussian blur, in pixels of the character image.
//  The blur lets strokes that are a pixel or two apart still count as similar. This value ranked
//  the look-alikes that OCR really mixes up the closest.
constexpr double BLUR_SIGMA = 3.0;

//  Width and height of the blurred images we compare. The blur removes the fine details, so half
//  the size is enough, and needs only a quarter of the work.
constexpr size_t BLURRED_IMAGE_SIZE = CHARACTER_IMAGE_SIZE / 2;

//  For each character, keep this many of its closest characters.
//  A score limit alone can't tell which pairs are close. Two unrelated characters with many
//  strokes can score higher than two similar ones with few strokes, e.g. "十" and "千".
constexpr size_t NUM_CLOSEST_CHARACTERS = 100;

//  Don't keep a pair with a lower score than this.
//  A character with very few strokes, e.g. "一", looks like almost no other character, so most of
//  its closest characters are unrelated.
constexpr double MIN_CLOSENESS = 0.6;

//  How many closest characters `make_closest_characters_list()` shows for each character.
constexpr size_t NUM_LISTED_CHARACTERS = 20;


//  A blurred character image, in the form that is fast to compare.
struct BlurredImage{
    //  The pixels row by row, from 0 (background) to 65535. Integers let the compiler use SIMD
    //  for the sums in `calculate_iou()`. It can't do so for floating point sums, as that would
    //  change the rounding.
    std::array<uint16_t, BLURRED_IMAGE_SIZE * BLURRED_IMAGE_SIZE> pixels;
    //  Sum of `pixels`.
    uint32_t pixel_sum;
};

//  Given a character image, return its blurred image.
BlurredImage make_blurred_image(const CharacterImage& character_image){
    const int image_size = int(CHARACTER_IMAGE_SIZE);
    const int blurred_image_size = int(BLURRED_IMAGE_SIZE);
    const cv::Mat character_pixels(
        image_size, image_size, CV_8UC1,
        const_cast<uint8_t*>(character_image.pixels.data())
    );

    //  Blur in floating point, so the faint edges of the blur don't get rounded away.
    cv::Mat blurred;
    character_pixels.convertTo(blurred, CV_32FC1, 1.0 / 255);
    //  `BORDER_CONSTANT` treats everything outside the image as background.
    cv::GaussianBlur(
        blurred, blurred, cv::Size(), BLUR_SIGMA, BLUR_SIGMA, cv::BORDER_CONSTANT
    );

    //  `INTER_AREA` sets each pixel to the average of the pixels it replaces.
    cv::Mat shrunk;
    cv::resize(
        blurred, shrunk, cv::Size(blurred_image_size, blurred_image_size),
        0, 0, cv::INTER_AREA
    );

    BlurredImage ret;
    cv::Mat ret_pixels(blurred_image_size, blurred_image_size, CV_16UC1, ret.pixels.data());
    shrunk.convertTo(ret_pixels, CV_16UC1, 65535);

    ret.pixel_sum = 0;
    for (uint16_t pixel : ret.pixels){
        ret.pixel_sum += pixel;
    }
    return ret;
}

//  Given two blurred images, return the intersection over union (IoU) of their pixels:
//      sum of min(pixel0, pixel1) / sum of max(pixel0, pixel1)
//  It ranges from 0 (no pixels in common) to 1 (same image).
double calculate_iou(const BlurredImage& image0, const BlurredImage& image1){
    uint32_t intersection = 0;
    for (size_t c = 0; c < image0.pixels.size(); c++){
        intersection += std::min(image0.pixels[c], image1.pixels[c]);
    }
    //  min(a, b) + max(a, b) = a + b, so we get the sum of max() without another loop.
    const uint32_t union_sum = image0.pixel_sum + image1.pixel_sum - intersection;
    //  Two empty images are the same image.
    return union_sum == 0 ? 1.0 : double(intersection) / union_sum;
}


//  One of the closest characters of a character.
struct ClosestCharacter{
    //  Index into the list of images.
    size_t image_index;
    double score;
};

//  Given all the blurred images and the index of one of them, return its closest characters in
//  any order.
std::vector<ClosestCharacter> find_closest_characters(
    const std::vector<BlurredImage>& blurred_images,
    size_t image_index
){
    std::vector<ClosestCharacter> closest_characters;
    for (size_t other_index = 0; other_index < blurred_images.size(); other_index++){
        if (other_index == image_index){
            continue;
        }
        const double score = calculate_iou(
            blurred_images[image_index], blurred_images[other_index]
        );
        if (score >= MIN_CLOSENESS){
            closest_characters.emplace_back(ClosestCharacter{other_index, score});
        }
    }

    if (closest_characters.size() > NUM_CLOSEST_CHARACTERS){
        std::nth_element(
            closest_characters.begin(),
            closest_characters.begin() + NUM_CLOSEST_CHARACTERS,
            closest_characters.end(),
            [](const ClosestCharacter& x, const ClosestCharacter& y){
                //  Compare the indices on a tie, so every run generates the same table.
                return x.score != y.score
                    ? x.score > y.score
                    : x.image_index < y.image_index;
            }
        );
        closest_characters.resize(NUM_CLOSEST_CHARACTERS);
    }
    return closest_characters;
}


}   //  namespace



CharacterClosenessTable find_close_characters(
    CancellableScope& scope,
    const std::vector<CharacterImage>& character_images
){
    ThreadPool& thread_pool = GlobalThreadPools::computation_normal();

    std::vector<BlurredImage> blurred_images(character_images.size());
    thread_pool.run_in_parallel(
        [&](size_t image_index){
            scope.throw_if_cancelled();
            blurred_images[image_index] = make_blurred_image(character_images[image_index]);
        },
        0, character_images.size()
    );

    //  The closest characters of each image.
    std::vector<std::vector<ClosestCharacter>> closest_characters(character_images.size());
    thread_pool.run_in_parallel(
        [&](size_t image_index){
            scope.throw_if_cancelled();
            closest_characters[image_index] = find_closest_characters(
                blurred_images, image_index
            );
        },
        0, character_images.size()
    );

    //  Add both directions, as "B" may not be among the closest characters of "A" when "A" is
    //  among those of "B".
    CharacterClosenessTable closeness_table;
    for (size_t image_index = 0; image_index < character_images.size(); image_index++){
        scope.throw_if_cancelled();
        const char32_t character = character_images[image_index].character;
        //  Create the entry even if there are no close characters.
        closeness_table.try_emplace(character);
        for (const ClosestCharacter& closest_character : closest_characters[image_index]){
            const char32_t close_character =
                character_images[closest_character.image_index].character;
            closeness_table[character][close_character] = closest_character.score;
            closeness_table[close_character][character] = closest_character.score;
        }
    }
    return closeness_table;
}


JsonObject character_closeness_to_json(const CharacterClosenessTable& closeness_table){
    JsonObject json;
    for (const auto& [character, close_characters] : closeness_table){
        std::map<std::string, std::string> percentage_to_characters;
        for (const auto& [close_character, score] : close_characters){
            //  List each pair only under the smaller code point.
            if (close_character < character){
                continue;
            }
            const std::string percentage = std::to_string(std::lround(score * 100));
            percentage_to_characters[percentage] += utf32_to_str(
                std::u32string(1, close_character)
            );
        }
        if (percentage_to_characters.empty()){
            continue;
        }

        JsonObject json_scores;
        for (auto& [percentage, characters] : percentage_to_characters){
            json_scores[percentage] = std::move(characters);
        }
        json[utf32_to_str(std::u32string(1, character))] = std::move(json_scores);
    }
    return json;
}


std::string make_closest_characters_list(const CharacterClosenessTable& closeness_table){
    std::string text;
    for (const auto& [character, close_characters] : closeness_table){
        std::vector<std::pair<char32_t, double>> sorted_characters(
            close_characters.begin(), close_characters.end()
        );
        //  Closest first. `stable_sort()` keeps equal scores in the order of their code points.
        std::stable_sort(
            sorted_characters.begin(), sorted_characters.end(),
            [](const auto& x, const auto& y){
                return x.second > y.second;
            }
        );
        if (sorted_characters.size() > NUM_LISTED_CHARACTERS){
            sorted_characters.resize(NUM_LISTED_CHARACTERS);
        }

        text += utf32_to_str(std::u32string(1, character)) + ":";
        const char* separator = " ";
        for (const auto& [close_character, score] : sorted_characters){
            text += separator;
            text += utf32_to_str(std::u32string(1, close_character));
            text += std::format(" {:.2f}", score);
            separator = ", ";
        }
        text += "\n";
    }
    return text;
}



// ============================================================================
//  Unit tests
// ============================================================================

namespace{


//  Draw a filled rectangle on a character image. `x` and `y` are its top left corner.
void draw_stroke(CharacterImage& image, size_t x, size_t y, size_t width, size_t height){
    for (size_t row = y; row < y + height; row++){
        for (size_t col = x; col < x + width; col++){
            image.pixels[row * CHARACTER_IMAGE_SIZE + col] = 255;
        }
    }
}

//  Draw simple versions of three characters, so the test doesn't need a font:
//  "日" (a box with a middle stroke), "目" (the same box with two middle strokes) and "一".
//  "日" and "目" look alike. "一" looks like neither of them.
std::vector<CharacterImage> make_test_images(){
    const size_t stroke_width = 4;

    CharacterImage box{};
    draw_stroke(box, 12, 4, stroke_width, 40);
    draw_stroke(box, 32, 4, stroke_width, 40);
    draw_stroke(box, 12, 4, 24, stroke_width);
    draw_stroke(box, 12, 40, 24, stroke_width);

    CharacterImage one_middle_stroke = box;
    one_middle_stroke.character = U'\u65e5';    //  日
    draw_stroke(one_middle_stroke, 12, 22, 24, stroke_width);

    CharacterImage two_middle_strokes = box;
    two_middle_strokes.character = U'\u76ee';   //  目
    draw_stroke(two_middle_strokes, 12, 16, 24, stroke_width);
    draw_stroke(two_middle_strokes, 12, 28, 24, stroke_width);

    CharacterImage single_stroke{};
    single_stroke.character = U'\u4e00';        //  一
    draw_stroke(single_stroke, 2, 22, 44, stroke_width);

    return {one_middle_stroke, two_middle_strokes, single_stroke};
}


class Test_CharacterCloseness : public UnitTest{
public:
    Test_CharacterCloseness()
        : UnitTest("OCR::CharacterCloseness")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope& scope) const override{
        const std::vector<CharacterImage> images = make_test_images();
        const char32_t sun = images[0].character;
        const char32_t eye = images[1].character;
        const char32_t one = images[2].character;
        const BlurredImage sun_image = make_blurred_image(images[0]);
        const BlurredImage eye_image = make_blurred_image(images[1]);
        const BlurredImage one_image = make_blurred_image(images[2]);

        //  1. A character is the same as itself.
        if (calculate_iou(sun_image, sun_image) != 1.0){
            return "The score of a character with itself is not 1.";
        }

        //  2. The order of the pair doesn't matter.
        const double look_alike_score = calculate_iou(sun_image, eye_image);
        const double unlike_score = calculate_iou(sun_image, one_image);
        if (look_alike_score != calculate_iou(eye_image, sun_image)
            || unlike_score != calculate_iou(one_image, sun_image)
        ){
            return "The score depends on the order of the pair.";
        }

        //  3. A look-alike pair scores well above an unlike pair.
        if (look_alike_score < 0.8 || unlike_score > 0.4){
            return std::format(
                "Look-alike pair scores {:.3f} and unlike pair scores {:.3f}.",
                look_alike_score, unlike_score
            );
        }

        //  4. The table holds only the look-alike pair, in both directions.
        const CharacterClosenessTable expected_table{
            {one, {}},
            {sun, {{eye, look_alike_score}}},
            {eye, {{sun, look_alike_score}}},
        };
        if (find_close_characters(scope, images) != expected_table){
            return "The closeness table is not the look-alike pair in both directions.";
        }

        //  5. The JSON lists each pair once and groups the characters that have the same score.
        const CharacterClosenessTable table{
            {U'a', {{U'b', 0.9}, {U'c', 0.904}, {U'd', 0.85}}},
            {U'b', {{U'a', 0.9}}},
            {U'c', {{U'a', 0.904}}},
            {U'd', {{U'a', 0.85}}},
        };
        const std::string json = character_closeness_to_json(table).dump(-1);
        if (json != R"({"a":{"85":"d","90":"bc"}})"){
            return "Wrong JSON: " + json;
        }

        //  6. The text lists the closest character first.
        const std::string list = make_closest_characters_list(table);
        if (!list.starts_with("a: c 0.90, b 0.90, d 0.85\nb: a 0.90\n")){
            return "Wrong list: " + list;
        }

        return true;
    }
};


}   //  namespace

void add_tests_CharacterCloseness(UnitTestDatabase& database){
    database.add<Test_CharacterCloseness>();
}


}
}
