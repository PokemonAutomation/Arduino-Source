/*  Bag Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BagDetector_H
#define PokemonAutomation_PokemonBDSP_BagDetector_H

#include <array>
#include "Common/Cpp/Color.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/VisualDetector.h"

namespace PokemonAutomation{
    class UnitTestDatabase;
namespace NintendoSwitch{
namespace PokemonBDSP{


//  Bag pockets, numbered left to right as the bag shows them.
enum class BagPocket{
    Unknown = 0,
    Medicine = 1,
    Balls = 2,
    BattleItems = 3,
    Berries = 4,
    OtherItems = 5,
    TMs = 6,
    Treasures = 7,
    KeyItems = 8,
};


//  Detects that the bag is open, on any pocket.
class BagDetector : public StaticScreenDetector{
public:
    BagDetector(Color color = COLOR_RED);

    virtual void make_overlays(VideoOverlaySet& items) const override;
    virtual bool detect(const ImageViewRGB32& screen) override;

private:
    Color m_color;
    ImageFloatBox m_title_left;
    ImageFloatBox m_title_right;
    ImageFloatBox m_frame;
};
class BagWatcher : public DetectorToFinder<BagDetector>{
public:
    BagWatcher(Color color = COLOR_RED)
        : DetectorToFinder("BagWatcher", std::chrono::milliseconds(250), color)
    {}
};


//  Reads which bag pocket is selected.
//  Based on bag_pocket_position() from the BDSP AutoStory work (PR #1717).
class BagPocketDetector{
public:
    BagPocketDetector(Color color = COLOR_RED);

    void make_overlays(VideoOverlaySet& items) const;

    //  Returns Unknown if the bag isn't open or the pocket is not clear.
    BagPocket detect(const ImageViewRGB32& screen);

private:
    Color m_color;
    BagDetector m_bag;
    std::array<ImageFloatBox, 8> m_tabs;
};


//  Reads which of the seven visible item rows has the cursor.
//  Based on bag_cursor_position() from the BDSP AutoStory work (PR #1717).
class BagCursorDetector{
public:
    BagCursorDetector(Color color = COLOR_RED);

    void make_overlays(VideoOverlaySet& items) const;

    //  Returns 1-7 from the top, or 0 if the bag isn't open or the row is not clear.
    int detect(const ImageViewRGB32& screen);

private:
    Color m_color;
    BagDetector m_bag;
    std::array<ImageFloatBox, 7> m_rows;
};


void add_tests_BagDetector(UnitTestDatabase& database);


}
}
}
#endif
