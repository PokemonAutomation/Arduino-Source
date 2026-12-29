/*  Dialogue Yellow Arrow Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <vector>
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Session.h"
#include "Kernels/Waterfill/Kernels_Waterfill_Types.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/Images/BinaryImage_FilterRgb32.h"
#include "CommonTools/Images/WaterfillUtilities.h"
#include "CommonTools/ImageMatch/ExactImageMatcher.h"
#include "CommonTools/ImageMatch/WaterfillTemplateMatcher.h"
#include "Tests/ImageUnitTest.h"
#include "Tests/TestUtils.h"
#include "PokemonLA_DialogYellowArrowDetector.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonLA{

namespace{
    //  This box covers all possible locations of the yellow arrow
    ImageFloatBox YELLOW_ARROW_BOX{0.720, 0.759, 0.049, 0.128};

    //  The color range of the arrow in the template image, PokemonLA/YellowArrow-Template.png.
    constexpr Color TEMPLATE_MIN_COLOR(0xff808008);
    constexpr Color TEMPLATE_MAX_COLOR(0xffffffff);
}

class DialogueYellowArrowMatcher : public ImageMatch::WaterfillTemplateMatcher{
public:
    DialogueYellowArrowMatcher();
    static const DialogueYellowArrowMatcher& instance();
};


DialogueYellowArrowMatcher::DialogueYellowArrowMatcher()
    : WaterfillTemplateMatcher(
        "PokemonLA/YellowArrow-Template.png",
        TEMPLATE_MIN_COLOR, TEMPLATE_MAX_COLOR, 200
    )
{
    m_aspect_ratio_lower = 0.9;
    m_aspect_ratio_upper = 1.1;
    m_area_ratio_lower = 0.9;
    m_area_ratio_upper = 1.1;
}

const DialogueYellowArrowMatcher& DialogueYellowArrowMatcher::instance(){
    static DialogueYellowArrowMatcher matcher;
    return matcher;
}

namespace{
const ImageMatch::ExactImageMatcher& masked_arrow_matcher(){
    static const ImageMatch::ExactImageMatcher matcher = [](){
        const ImageRGB32& arrow_box = DialogueYellowArrowMatcher::instance().image_template();
        PackedBinaryMatrix matrix = compress_rgb32_to_binary_range(
            arrow_box, (uint32_t)TEMPLATE_MIN_COLOR, (uint32_t)TEMPLATE_MAX_COLOR
        );
        std::unique_ptr<Kernels::Waterfill::WaterfillSession> session = 
            Kernels::Waterfill::make_WaterfillSession(matrix);
        std::unique_ptr<Kernels::Waterfill::WaterfillIterator> finder = 
            session->make_iterator(1);
        Kernels::Waterfill::WaterfillObject object;
        Kernels::Waterfill::WaterfillObject arrow;
        while (finder->find_next(object, true)){
            if (object.area > arrow.area){
                arrow = std::move(object);
            }
        }
        ImageRGB32 masked_arrow = extract_box_reference(arrow_box, arrow).copy();
        filter_by_mask(arrow.packed_matrix(), masked_arrow, Color(0), true);
        return ImageMatch::ExactImageMatcher(std::move(masked_arrow));
    }();
    return matcher;
}
}



DialogYellowArrowDetector::DialogYellowArrowDetector(
    Logger& logger, VideoOverlay& overlay,
    bool stop_on_detected
)
    : VisualInferenceCallback("DialogYellowArrowDetector")
    , m_logger(logger)
    , m_stop_on_detected(stop_on_detected)
{}


void DialogYellowArrowDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(COLOR_RED, YELLOW_ARROW_BOX);
}
bool DialogYellowArrowDetector::process_frame(const ImageViewRGB32& frame, WallClock timestamp){
    const std::vector<std::pair<uint32_t, uint32_t>> filters = {
        {combine_rgb(160, 160, 0), combine_rgb(255, 255, 255)},
        {combine_rgb(200, 200, 0), combine_rgb(255, 255, 255)},
        {combine_rgb(200, 200, 0), combine_rgb(255, 255, 180)},
        {combine_rgb(170, 170, 0), combine_rgb(255, 255, 110)},
        {combine_rgb(170, 180, 0), combine_rgb(255, 255, 160)},
        {combine_rgb(140, 140, 0), combine_rgb(255, 255, 180)},
    };

    //  The arrow is always the same size on screen: about 260 pixels on a 1920x1080 screenshot.
    const double screen_scale = frame.height() / 1080.0;
    const size_t min_size = size_t(200 * screen_scale * screen_scale);
    const size_t max_size = size_t(350 * screen_scale * screen_scale);

    const double max_rmsd = 85;

    //  rmsd_masked() comparison is like a shape/contour comparison.
    const double max_rmsd_masked = 320;

    const bool detected = match_template_masked_by_waterfill(
        frame.size(),
        extract_box_reference(frame, YELLOW_ARROW_BOX),
        DialogueYellowArrowMatcher::instance(),
        masked_arrow_matcher(),
        filters,
        {min_size, max_size},
        max_rmsd,
        max_rmsd_masked,
        [](Kernels::Waterfill::WaterfillObject& object) -> bool { return true; }
    );

    if (detected){
        m_logger.debug("Detected yellow arrow in transparent dialogue box.", COLOR_PURPLE);
    }

    m_detected.store(detected, std::memory_order_release);

#if 0
    if (detected){
        static size_t c = 0;
        frame.save("YellowArrowTriggered-" + std::to_string(c++) + ".png");
    }
#endif

    return detected && m_stop_on_detected;
}





class Test_DialogYellowArrowDetector : public ImageUnitTest{
public:
    Test_DialogYellowArrowDetector(
        const std::string& image,
        bool expected
    )
        : ImageUnitTest("PokemonLA::DialogYellowArrowDetector - " + image, {image})
        , m_expected(expected)
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        DummyVideoOverlay overlay;
        DialogYellowArrowDetector detector(logger, overlay, true);
        const ImageRGB32& image = images[0];
        return detector.process_frame(image, current_time()) == m_expected;
    };

private:
    bool m_expected;
};


void add_tests_DialogYellowArrowDetector(UnitTestDatabase& database){
    database.add<Test_DialogYellowArrowDetector>("PokemonLA/DialogueYellowArrowDetector/macOS_bright/MirelandsMai_True.png", true);
    database.add<Test_DialogYellowArrowDetector>("PokemonLA/DialogueYellowArrowDetector/WinMyPin/ProfessorNight_True.png", true);
    database.add<Test_DialogYellowArrowDetector>("PokemonLA/DialogueYellowArrowDetector/WinShadowCast/ProfessorNight_True.png", true);

}



}
}
}
