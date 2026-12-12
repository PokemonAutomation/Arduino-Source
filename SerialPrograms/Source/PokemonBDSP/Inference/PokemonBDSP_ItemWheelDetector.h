/*  Registered Item Wheel Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_ItemWheelDetector_H
#define PokemonAutomation_PokemonBDSP_ItemWheelDetector_H

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/VisualDetector.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{


//  The registered item wheel, opened with Plus.
class ItemWheelDetector : public StaticScreenDetector{
public:
    //  With "shown" false, detects that the wheel is gone instead.
    ItemWheelDetector(bool shown, Color color = COLOR_CYAN);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

    static bool wheel_shown(const ImageViewRGB32& screen);

private:
    bool m_shown;
    Color m_color;
};
class ItemWheelWatcher : public DetectorToFinder<ItemWheelDetector>{
public:
    ItemWheelWatcher(bool shown, Color color = COLOR_CYAN)
        : DetectorToFinder("ItemWheelWatcher", std::chrono::milliseconds(100), shown, color)
    {}
};


void add_tests_ItemWheelDetector(UnitTestDatabase& database);


}
}
}
#endif
