/*  Bag Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BagDetector_H
#define PokemonAutomation_PokemonBDSP_BagDetector_H

#include <array>
#include <chrono>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"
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
//  Waits until the same pocket has been selected for "duration".
class BagPocketWatcher : public BagPocketDetector, public VisualInferenceCallback{
public:
    BagPocketWatcher(
        Color color = COLOR_RED,
        std::chrono::milliseconds duration = std::chrono::milliseconds(200)
    );

    virtual void make_overlays(VideoOverlaySet& items) const override;

    using VisualInferenceCallback::process_frame;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  The pocket, once process_frame() returns true. Otherwise, Unknown.
    BagPocket last_detected() const{ return m_last_detected; }

private:
    std::chrono::milliseconds m_duration;
    WallClock m_start = WallClock::min();
    BagPocket m_current = BagPocket::Unknown;
    BagPocket m_last_detected = BagPocket::Unknown;
};


//  Reads which of the seven visible item rows has the cursor.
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
//  Waits until the cursor has been on the same row for "duration".
class BagCursorWatcher : public BagCursorDetector, public VisualInferenceCallback{
public:
    BagCursorWatcher(
        Color color = COLOR_RED,
        std::chrono::milliseconds duration = std::chrono::milliseconds(200)
    );

    virtual void make_overlays(VideoOverlaySet& items) const override;

    using VisualInferenceCallback::process_frame;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  The row, once process_frame() returns true. Otherwise, 0.
    int last_detected() const{ return m_last_detected; }

private:
    std::chrono::milliseconds m_duration;
    WallClock m_start = WallClock::min();
    int m_current = 0;
    int m_last_detected = 0;
};


void add_tests_BagDetector(UnitTestDatabase& database);


}
}
}
#endif
