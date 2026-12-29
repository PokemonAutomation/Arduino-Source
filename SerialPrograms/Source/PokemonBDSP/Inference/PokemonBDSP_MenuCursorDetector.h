/*  Menu Cursor Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_MenuCursorDetector_H
#define PokemonAutomation_PokemonBDSP_MenuCursorDetector_H

#include <chrono>
#include <string>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"

namespace PokemonAutomation{
class UnitTestDatabase;
class VideoOverlaySet;

namespace NintendoSwitch{
namespace PokemonBDSP{


enum class MenuCursorPosition{
    UNKNOWN = -1,
    POKEDEX = 0,
    POKEMON = 1,
    BAG = 2,
    CARD = 3,
    OPTIONS = 4,
    MAP = 5,
    CAPSULES = 6,
    MYSTERYGIFT = 7,
};

std::string menu_cursor_to_string(MenuCursorPosition pos);

//  Where "item" sits in a menu with "icon_count" icons, which fill rows of four.
//  Returns -1 if that menu doesn't have it.
int menu_cursor_slot(MenuCursorPosition item, int icon_count);

// Identifies the selected X-menu icon in the default story unlock order.
// User-reordered icons are not supported. Uses relative grayscale brightness
// at two selection borders, not a fixed dark RGB threshold or icon templates.
// Grayscale reduces sensitivity to tint; clipping and heavy blur can still
// erase the border contrast. Callers should wait for a stable menu frame.
class MenuCursorDetector{
public:
    explicit MenuCursorDetector(Color color = COLOR_RED);
    void make_overlays(VideoOverlaySet& items) const;

    //  Returns UNKNOWN outside the menu or when no unique selection is visible.
    //  On success, icon_count receives the visible layout size (2-8); otherwise 0.
    MenuCursorPosition detect(const ImageViewRGB32& screen, int* icon_count = nullptr) const;

private:
    Color m_color;
    struct IconBoxes{
        ImageFloatBox icon;
        ImageFloatBox right;
        ImageFloatBox right_inside;
        ImageFloatBox bottom;
        ImageFloatBox bottom_inside;
    };
    IconBoxes m_icons[8];
};
//  Waits until the cursor has been on the same icon for "duration".
class MenuCursorWatcher : public MenuCursorDetector, public VisualInferenceCallback{
public:
    explicit MenuCursorWatcher(
        Color color = COLOR_RED,
        std::chrono::milliseconds duration = std::chrono::milliseconds(200)
    );

    virtual void make_overlays(VideoOverlaySet& items) const override;

    using VisualInferenceCallback::process_frame;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    //  The selected icon, once process_frame() returns true. Otherwise, UNKNOWN.
    MenuCursorPosition last_detected() const{ return m_last_detected; }
    //  How many icons the menu has, once process_frame() returns true. Otherwise, 0.
    int icon_count() const{ return m_last_icon_count; }

private:
    std::chrono::milliseconds m_duration;
    WallClock m_start = WallClock::min();
    MenuCursorPosition m_current = MenuCursorPosition::UNKNOWN;
    MenuCursorPosition m_last_detected = MenuCursorPosition::UNKNOWN;
    int m_current_icon_count = 0;
    int m_last_icon_count = 0;
};

void add_tests_MenuCursorDetector(UnitTestDatabase& database);

}
}
}
#endif
