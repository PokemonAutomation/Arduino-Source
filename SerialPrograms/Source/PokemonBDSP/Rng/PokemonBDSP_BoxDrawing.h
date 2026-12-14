/*  BDSP Box Drawing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PokemonBDSP_BoxDrawing_H
#define PokemonAutomation_PokemonBDSP_BoxDrawing_H

#include <atomic>
#include <optional>
#include <string>
#include <utility>
#include "Common/Cpp/Color.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Options/ButtonOption.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/Options/BoxOption.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "NintendoSwitch/Controllers/Procon/NintendoSwitch_ProController.h"

namespace PokemonAutomation{
    class Logger;
namespace NintendoSwitch{
namespace PokemonBDSP{


class BoxConfirmButton : public ButtonOption{
public:
    explicit BoxConfirmButton(std::string text);

    void ready();
    void idle();
    bool pressed() const{ return m_pressed.load(std::memory_order_relaxed); }

    virtual void press_button() override;

private:
    std::atomic<bool> m_pressed;
};


//  While this exists, dragging the mouse across the video sets "box" and shows it.
class BoxDrawSession : public VideoDisplayHidListener{
public:
    BoxDrawSession(VideoOverlay& overlay, BoxOption& box, Color color, std::string label);
    ~BoxDrawSession();
    BoxDrawSession(const BoxDrawSession&) = delete;
    void operator=(const BoxDrawSession&) = delete;

    virtual void on_mouse_press(double x, double y) override;
    virtual void on_mouse_release(double x, double y) override;
    virtual void on_mouse_move(double x, double y) override;

private:
    void redraw();

private:
    VideoOverlay& m_overlay;
    BoxOption& m_box;
    Color m_color;
    std::string m_label;

    Mutex m_lock;
    VideoOverlaySet m_overlays;
    std::optional<std::pair<double, double>> m_start;
};


//  Let the user draw "box" on the video, until they press "button" or "timeout" passes.
//  Returns true if they pressed the button.
bool wait_for_drawn_box(
    Logger& logger,
    VideoOverlay& overlay,
    ProControllerContext& context,
    BoxOption& box,
    BoxConfirmButton& button,
    Seconds timeout
);


}
}
}
#endif
