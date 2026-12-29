/*  Fly Prompt Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_FlyPromptDetector_H
#define PokemonAutomation_PokemonBDSP_FlyPromptDetector_H

#include "Common/Cpp/Color.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/VisualDetector.h"

namespace PokemonAutomation{
    class UnitTestDatabase;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  On the Town Map, detects the "A Fly" prompt, which only shows with the cursor on a place to fly to.
//  This does not check that the map is open.
//  From fly_to() in the BDSP AutoStory work (PR #1717).
class FlyPromptDetector : public StaticScreenDetector{
public:
    FlyPromptDetector(Color color = COLOR_RED);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    Color m_color;
    ImageFloatBox m_box;
};
class FlyPromptWatcher : public DetectorToFinder<FlyPromptDetector>{
public:
    FlyPromptWatcher(Color color = COLOR_RED)
        : DetectorToFinder("FlyPromptWatcher", std::chrono::milliseconds(250), color)
    {}
};


void add_tests_FlyPromptDetector(UnitTestDatabase& database);


}
}
}
#endif
