/*  Box View Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_BoxViewDetector_H
#define PokemonAutomation_PokemonHome_BoxViewDetector_H

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "CommonTools/VisualDetector.h"
#include "VideoGames/PokemonHome/Inference/PokemonHome_ButtonDetector.h"

namespace PokemonAutomation{
class Logger;
namespace NintendoSwitch{
namespace PokemonHome{

class BoxViewDetector : public StaticScreenDetector{
public:
    BoxViewDetector(VideoOverlay* overlay = nullptr);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override{ return detect(screen, false); }
    //  Match the footer prompt for the given held state.
    bool detect(const ImageViewRGB32& screen, bool holding_pokemon);
    virtual void reset_state() override{
        m_button_plus_detector.reset_state();
        m_button_cancel_detector.reset_state();
    }

private:
    ButtonDetector m_button_plus_detector;
    ButtonDetector m_button_cancel_detector;

};
class BoxViewWatcher : public DetectorToFinder<BoxViewDetector>{
public:
    BoxViewWatcher(VideoOverlay* overlay = nullptr)
        : DetectorToFinder("BoxViewWatcher", Milliseconds(100), overlay)
    {}
};

void add_tests_BoxViewDetector(UnitTestDatabase& database);

}
}
}
#endif
