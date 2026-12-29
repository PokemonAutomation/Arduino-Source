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
    Sinnoh,     //  the list is showing, for the Sinnoh Pokedex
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
    //  The top of the screen is yellow for the National Pokedex, and blue for the Sinnoh one.
    static bool is_national(const ImageViewRGB32& screen);

    //  Whether the entry in a row was seen, so it shows an icon instead of a "?".
    //  Row 0 is the cursor's, 1 is the one below it, and -1 the one above.
    //  Rows from -3 to 3 show in full. A row past the end of the list counts as not seen.
    static bool entry_seen(const ImageViewRGB32& screen, int row);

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
