/*  Fly Prompt Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "Tests/ImageUnitTest.h"
#include "PokemonBDSP_FlyPromptDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


FlyPromptDetector::FlyPromptDetector(Color color)
    : m_color(color)
    , m_box(0.540, 0.960, 0.070, 0.035)
{}
void FlyPromptDetector::make_overlays(VideoOverlaySet& items) const{
    items.add(m_color, m_box);
}
bool FlyPromptDetector::detect(const ImageViewRGB32& screen){
    //  The bar is one color without the prompt.
    return image_stats(extract_box_reference(screen, m_box)).stddev.sum() > 30;
}



namespace{

class Test_FlyPromptDetector : public ImageUnitTest{
public:
    Test_FlyPromptDetector(const std::string& image, bool detected)
        : ImageUnitTest("PokemonBDSP::FlyPromptDetector - " + image, {image})
        , m_detected(detected)
    {
        m_memory += MAX_TEST_IMAGE_RGB32_BYTES;
    }

    UnitTestResult run_on_images(Logger&, CancellableScope&, const std::vector<ImageRGB32>& images) const override{
        for (size_t width : {size_t(1920), size_t(1280), size_t(960)}){
            const ImageRGB32 scaled = images[0].scale_to(width, width * 9 / 16);
            bool detected = FlyPromptDetector().detect(scaled);
            if (detected != m_detected){
                return std::format("At {}px: expected detected={}, read {}.", width, m_detected, detected);
            }
        }
        return true;
    }

private:
    bool m_detected;
};

}

void add_tests_FlyPromptDetector(UnitTestDatabase& database){
    const std::string folder = "PokemonBDSP/FlyPromptDetector/";
    for (const char* image : {"SolaceonTown_True.png", "HearthomeCity_True.png", "TwinleafTown_True.png"}){
        database.add<Test_FlyPromptDetector>(folder + image, true);
    }
    //  The prompt also doesn't show for towns when the player is somewhere Fly can't be used.
    for (const char* image : {
        "SolaceonTown_False.png",
        "Route209_False.png",
        "HearthomeCity_False.png",
        "Route221_False.png",
        "NoLocation_False.png",
        "IronIsland_False.png",
        "ResortArea_False.png",
        "TwinleafTown_False.png",
    }){
        database.add<Test_FlyPromptDetector>(folder + image, false);
    }
}


}
}
}
