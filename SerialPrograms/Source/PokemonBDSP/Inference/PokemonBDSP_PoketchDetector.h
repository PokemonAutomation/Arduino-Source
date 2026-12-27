/*  Poketch Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_PoketchDetector_H
#define PokemonAutomation_PokemonBDSP_PoketchDetector_H

#include "Common/Cpp/Color.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/VisualDetector.h"

namespace PokemonAutomation{
    class UnitTestDatabase;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Detects the small view of the Poketch, in the top right corner, by its red button.
//  Based on PoketchButtonDetector from the BDSP AutoStory work (PR #1717).
class SmallPoketchDetector : public StaticScreenDetector{
public:
    SmallPoketchDetector(Color color = COLOR_RED);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    Color m_color;
    ImageFloatBox m_button;
};
class SmallPoketchWatcher : public DetectorToFinder<SmallPoketchDetector>{
public:
    SmallPoketchWatcher(Color color = COLOR_RED)
        : DetectorToFinder("SmallPoketchWatcher", std::chrono::milliseconds(250), color)
    {}
};


//  With the small Poketch on the Marking Map app, detects a roaming Pokemon's icon on Route 202.
//  The icon blinks, so this has to be watched for a few seconds.
class MarkingMapRoute202Detector : public StaticScreenDetector{
public:
    MarkingMapRoute202Detector(Color color = COLOR_RED);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    Color m_color;
    SmallPoketchDetector m_poketch;
    ImageFloatBox m_icon;
};
class MarkingMapRoute202Watcher : public DetectorToFinder<MarkingMapRoute202Detector>{
public:
    MarkingMapRoute202Watcher(Color color = COLOR_RED)
        : DetectorToFinder("MarkingMapRoute202Watcher", std::chrono::milliseconds(100), color)
    {}
};


void add_tests_PoketchDetector(UnitTestDatabase& database);


}
}
}
#endif
