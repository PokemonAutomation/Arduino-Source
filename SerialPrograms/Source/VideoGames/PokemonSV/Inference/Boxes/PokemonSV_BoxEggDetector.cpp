/*  Box Eggs Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/Containers/FixedLimitVector.tpp"
#include "Common/Cpp/Exceptions.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Types.h"
#include "CommonFramework/StaticGlobals.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonFramework/ImageTools/ImageDiff.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "CommonTools/Images/WaterfillUtilities.h"
#include "CommonTools/ImageMatch/WaterfillTemplateMatcher.h"
#include "Tests/ImageUnitTest.h"
#include "VideoGames/PokemonSV/Inference/Boxes/PokemonSV_BoxDetection.h"
#include "PokemonSV_BoxEggDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonSV{

namespace{

class EggMatcher : public ImageMatch::WaterfillTemplateMatcher{
public:
    EggMatcher()
        : WaterfillTemplateMatcher(
            "PokemonSV/Egg-Template.png", Color(100,100,100), Color(255, 255, 255), 50
        )
        //  The template keeps only the white part of the egg: its spots and the shaded bottom are transparent.
        //  So its opaque pixels mark where a candidate egg must be white.
        , m_white_part(compress_rgb32_to_binary_range(image_template(), 128, 255, 0, 255, 0, 255, 0, 255))
    {
        m_aspect_ratio_lower = 0.9;
        m_aspect_ratio_upper = 1.2;
        m_area_ratio_lower = 0.9;
        m_area_ratio_upper = 1.2;

        const double template_brightness = m_matcher->stats().average.sum();
        m_rgb_sum = template_brightness / MAX_BRIGHTNESS_RATIO;
    }

    static const ImageMatch::WaterfillTemplateMatcher& instance(){
        static EggMatcher matcher;
        return matcher;
    }

    //  Like `WaterfillTemplateMatcher::rmsd_original()`, but first make the candidate as bright as the template.
    //  The template's white intensity (as uint8) is about 254, but a dark capture card can show the egg's white at about 175.
    //  Steps:
    //   1. Scale the candidate image size to the template size
    //   2. Use solid color check `is_white()` to filter out non-uniform color input.
    //   3. Multiply all three channels of the candidate by one ratio, so its average brightness on the template's white
    //      part equals the template's.
    //   4. Compute the RMSD against the template as usual.
    virtual double rmsd_original(
        Resolution input_resolution,
        const ImageViewRGB32& original_image,
        const WaterfillObject& object
    ) const override{
        if (!check_aspect_ratio(object.width(), object.height())){
            return 99999.;
        }
        if (!check_area_ratio(object.area_ratio())){
            return 99999.;
        }

        const ImageRGB32& image_template = this->image_template();
        ImageRGB32 candidate = extract_box_reference(original_image, object).scale_to(
            image_template.width(), image_template.height()
        );
        //  Make the candidate transparent where the template is transparent, so
        //  `image_stats()` only counts the pixels that should be white. The RMSD
        //  ignores those pixels anyway.
        filter_by_mask(m_white_part, candidate, Color(0), true);
        const ImageStats stats = image_stats(candidate);
        const double template_brightness = m_matcher->stats().average.sum();
        
        //  The white part of a real egg is not fully uniform: its spots depend on
        //  the species, and the egg's dark outline can fall inside the template's
        //  white part. On our test images the real egg can have MAX_STDDEV_SUM as
        //  high as 130, so we put a threshold of 150 here.
        const double MAX_STDDEV_SUM = 150;
        
        if (!is_white(stats, m_rgb_sum, MAX_STDDEV_SUM)){
            if (STATIC_GLOBALS.IMAGE_TEMPLATE_MATCHING){
                global_logger_command_line().verbose(std::format(
                    "EggMatcher: not white, average {}, stddev sum {:.4g}",
                    stats.average.to_string(), stats.stddev.sum()
                ));
            }
            return 99999.;
        }

        const double brightness_ratio = template_brightness / stats.average.sum();
        ImageMatch::scale_brightness(candidate, FloatPixel(brightness_ratio, brightness_ratio, brightness_ratio));
        const double rmsd = this->rmsd(input_resolution, candidate);
        if (STATIC_GLOBALS.IMAGE_TEMPLATE_MATCHING){
            global_logger_command_line().verbose(std::format(
                "EggMatcher: brightness ratio {:.4g}, rmsd {:.4g}", brightness_ratio, rmsd
            ));
        }
        return rmsd;
    }

private:
    //  The most a candidate may be brightened to match the template.
    static constexpr double MAX_BRIGHTNESS_RATIO = 1.5;

    PackedBinaryMatrix m_white_part;
    //  Thresold for the sum of the average rgb of a candidate.
    //  The candidate must be at least 1 / `MAX_BRIGHTNESS_RATIO` as bright as
    //  the template.
    double m_rgb_sum = 0.0;
};

} //  end anonymous namespace




BoxCurrentEggDetector::BoxCurrentEggDetector(Color color)
: m_color(color), m_box{0.659, 0.082, 0.329, 0.043} {}

void BoxCurrentEggDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_box);
}

bool BoxCurrentEggDetector::detect(const ImageViewRGB32& frame){
    const auto stats = image_stats(extract_box_reference(frame, m_box));
    return stats.stddev.sum() < 20;
}


BoxEggDetector::BoxEggDetector(BoxCursorLocation side, uint8_t row, uint8_t col, Color color)
: m_color(color){
    if (side == BoxCursorLocation::PARTY){
        m_box = ImageFloatBox(0.149, 0.1165 * row + 0.235, 0.033, 0.066);
    }else if (side == BoxCursorLocation::SLOTS){
        m_box = ImageFloatBox(0.0656 * col + 0.249, 0.1165 * row + 0.235, 0.033, 0.066);
    }else{
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "INVALID BoxCursorLocation for BoxEggDetector");
    }
}

void BoxEggDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_box);
}

bool BoxEggDetector::detect(const ImageViewRGB32& frame){
    //  The egg template is the white part of the egg. Each filter keeps the pixels bright enough to be that white,
    //  first for bright capture cards, then for darker ones.
    const std::vector<std::pair<uint32_t, uint32_t>> filters = {
        {combine_rgb(200, 200, 200), combine_rgb(255, 255, 255)},
        {combine_rgb(180, 180, 180), combine_rgb(255, 255, 255)},
        {combine_rgb(150, 150, 150), combine_rgb(255, 255, 255)},
    };

    const double screen_rel_size = (frame.height() / 1080.0);

    const size_t min_size = size_t(screen_rel_size * screen_rel_size * 700);

    return match_template_by_waterfill(
        frame.size(),
        extract_box_reference(frame, m_box), 
        EggMatcher::instance(),
        filters,
        {min_size, SIZE_MAX},
        70,
        [&](Kernels::Waterfill::WaterfillObject& object) -> bool { return true; }
    );
}


BoxEggPartyColumnWatcher::BoxEggPartyColumnWatcher(Color color)
    : VisualInferenceCallback("BoxEggPartyColumnWatcher")
    , m_egg_watchers(5), m_empty_watchers(5)
{
    for (uint8_t i = 0; i < 5; i++){
        m_egg_watchers.emplace_back(
            BoxCursorLocation::PARTY,
            (uint8_t)(i + 1), (uint8_t)0,
            BoxEggWatcher::FinderType::CONSISTENT,
            color
        );
        m_empty_watchers.emplace_back(
            BoxCursorLocation::PARTY,
            (uint8_t)(i + 1), (uint8_t)0,
            BoxEmptySlotWatcher::FinderType::CONSISTENT,
            color
        );
    }
}

void BoxEggPartyColumnWatcher::make_overlays(VideoOverlaySet& items) const{
    for (int i = 0; i < 5; i++){
        m_egg_watchers[i].make_overlays(items);
        m_empty_watchers[i].make_overlays(items);
    }
}

bool BoxEggPartyColumnWatcher::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    bool all_certain = true;
    for (int i = 0; i < 5; i++){
        //  Return true if an egg is detected
        const bool egg_certain =  m_egg_watchers[i].process_frame(frame, timestamp);
        //  Return true if it is sure that the slot is empty or not
        const bool empty_certain = m_empty_watchers[i].process_frame(frame, timestamp);

        if (!egg_certain || !empty_certain){
            all_certain = false;
        }
    }
    return all_certain;
}

uint8_t BoxEggPartyColumnWatcher::num_eggs_found() const{
    uint8_t num_eggs = 0;
    for (int i = 0; i < 5; i++){
        if (m_egg_watchers[i].consistent_result()){
            num_eggs++;
        }
    }
    return num_eggs;
}

uint8_t BoxEggPartyColumnWatcher::num_non_egg_pokemon_found() const{
    uint8_t num_pokemon = 0;
    for (int i = 0; i < 5; i++){
        if (m_empty_watchers[i].consistent_result() == false && m_egg_watchers[i].consistent_result() == false){
            num_pokemon++;
        }
    }
    return num_pokemon;
}


class Test_BoxCurrentEggDetector : public ImageUnitTest{
public:
    Test_BoxCurrentEggDetector(const std::string& image, bool expected)
        : ImageUnitTest("PokemonSV::BoxCurrentEggDetector - " + image, {image})
        , m_expected(expected)
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        BoxCurrentEggDetector detector(COLOR_RED);
        const ImageRGB32& image = images[0];
        return detector.detect(image) == m_expected;
    }

private:
    bool m_expected;
};

class Test_BoxPartyEggDetector : public ImageUnitTest{
public:
    Test_BoxPartyEggDetector(const std::string& image, int target)
        : ImageUnitTest("PokemonSV::BoxPartyEggDetector - " + image, {image})
        , m_target(target)
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        uint8_t num_eggs = 0;
        const ImageRGB32& image = images[0];
        for (uint8_t i = 0; i < 5; i++){
            BoxEggDetector detector(BoxCursorLocation::PARTY, i + 1, 0);
            if (detector.detect(image)){
                num_eggs++;
            }
        }
        return (int)num_eggs == m_target;
    }

private:
    int m_target;
};


void add_tests_BoxEggDetector(UnitTestDatabase& database){
    database.add<Test_BoxCurrentEggDetector>("PokemonSV/BoxEggDetector/default_False.png", false);
    database.add<Test_BoxCurrentEggDetector>("PokemonSV/BoxEggDetector/default_True.png", true);
    database.add<Test_BoxPartyEggDetector>("PokemonSV/BoxPartyEggDetector/Cursor_1_Eggs_5.png", 5);
    database.add<Test_BoxPartyEggDetector>("PokemonSV/BoxPartyEggDetector/Dark_screen_5.png", 5);
    database.add<Test_BoxPartyEggDetector>("PokemonSV/BoxPartyEggDetector/Ditto_Sprigatito_Egg_1.png", 1);
    database.add<Test_BoxPartyEggDetector>("PokemonSV/BoxPartyEggDetector/Talonflame_egg_5.png", 5);
}


}
}
}
