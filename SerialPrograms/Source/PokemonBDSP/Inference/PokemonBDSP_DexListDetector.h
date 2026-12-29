/*  Pokedex List Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_DexListDetector_H
#define PokemonAutomation_PokemonBDSP_DexListDetector_H

#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/VisualDetector.h"

namespace PokemonAutomation{
    class UnitTestDatabase;
namespace NintendoSwitch{
namespace PokemonBDSP{


enum class DexListCheck{
    Open,       //  the list is showing
    AtTop,      //  the list is showing, with nothing above the cursor
    AtBottom,   //  the list is showing, with nothing below the cursor
};


//  The Pokedex list keeps the cursor row in the same place. 
//  Past either end of the list, there is just the blue background.
class DexListDetector : public StaticScreenDetector{
public:
    DexListDetector(DexListCheck check, Color color = COLOR_CYAN);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

    static bool list_open(const ImageViewRGB32& screen);
    static bool at_top(const ImageViewRGB32& screen);
    static bool at_bottom(const ImageViewRGB32& screen);

private:
    DexListCheck m_check;
    Color m_color;
};
class DexListWatcher : public DetectorToFinder<DexListDetector>{
public:
    DexListWatcher(DexListCheck check, Color color = COLOR_CYAN)
        : DetectorToFinder("DexListWatcher", std::chrono::milliseconds(250), check, color)
    {}
};


void add_tests_DexListDetector(UnitTestDatabase& database);


}
}
}
#endif
