/*  Menu Selection Arrow Detector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonHome_MenuSelectionArrowDetector_H
#define PokemonAutomation_PokemonHome_MenuSelectionArrowDetector_H

#include <optional>
#include "Common/Cpp/Color.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonTools/InferenceCallbacks/VisualInferenceCallback.h"

namespace PokemonAutomation{

class UnitTestDatabase;

namespace NintendoSwitch{
namespace PokemonHome{


class MenuSelectionArrowDetector{
public:
    MenuSelectionArrowDetector(Color color = COLOR_RED) : m_color(color) {}

    void make_overlays(VideoOverlaySet& items) const;
    //  Return the normalized bounds of the arrow in a Pokémon's context menu.
    std::optional<ImageFloatBox> detect(const ImageViewRGB32& screen) const;

private:
    Color m_color;
};

class MenuSelectionArrowWatcher : public MenuSelectionArrowDetector, public VisualInferenceCallback{
public:
    //  With a previous arrow, wait for the selection to move down one menu item.
    MenuSelectionArrowWatcher(Color color, std::optional<ImageFloatBox> previous_arrow = std::nullopt);

    virtual void make_overlays(VideoOverlaySet& items) const override{
        MenuSelectionArrowDetector::make_overlays(items);
    }

    using VisualInferenceCallback::process_frame;
    virtual bool process_frame(const ImageViewRGB32& frame, WallClock timestamp) override;

    const std::optional<ImageFloatBox>& last_detected() const{ return m_last_detected; }

private:
    std::optional<ImageFloatBox> m_previous_arrow;
    std::optional<ImageFloatBox> m_last_detected;
};

void add_tests_MenuSelectionArrowDetector(UnitTestDatabase& database);

}
}
}
#endif
