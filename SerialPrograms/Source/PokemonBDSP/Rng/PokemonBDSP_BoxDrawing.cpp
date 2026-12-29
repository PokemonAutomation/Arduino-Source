/*  BDSP Box Drawing
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_BoxDrawing.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


BoxConfirmButton::BoxConfirmButton(std::string text)
    : ButtonOption("", ButtonCell::DISABLED, std::move(text), 0, 16)
    , m_pressed(false)
{}
void BoxConfirmButton::ready(){
    m_pressed.store(false, std::memory_order_relaxed);
    set_enabled(true);
}
void BoxConfirmButton::idle(){
    set_enabled(false);
}
void BoxConfirmButton::press_button(){
    m_pressed.store(true, std::memory_order_relaxed);
    set_enabled(false);
}


BoxDrawSession::BoxDrawSession(VideoOverlay& overlay, BoxOption& box, Color color, std::string label)
    : m_overlay(overlay)
    , m_box(box)
    , m_color(color)
    , m_label(std::move(label))
    , m_overlays(overlay)
{
    redraw();
    overlay.add_hid_listener(*this);
}
BoxDrawSession::~BoxDrawSession(){
    m_overlay.remove_hid_listener(*this);
}

void BoxDrawSession::redraw(){
    std::lock_guard<Mutex> lg(m_lock);
    m_overlays.clear();
    m_overlays.add(m_color, m_box, m_label);
}

void BoxDrawSession::on_mouse_press(double x, double y){
    std::lock_guard<Mutex> lg(m_lock);
    m_start.emplace(x, y);
}
void BoxDrawSession::on_mouse_release(double x, double y){
    std::lock_guard<Mutex> lg(m_lock);
    m_start.reset();
}
void BoxDrawSession::on_mouse_move(double x, double y){
    {
        std::lock_guard<Mutex> lg(m_lock);
        if (!m_start){
            return;
        }
        x = std::clamp(x, 0.0, 1.0);
        y = std::clamp(y, 0.0, 1.0);
        double left = std::min(m_start->first, x);
        double right = std::max(m_start->first, x);
        double top = std::min(m_start->second, y);
        double bottom = std::max(m_start->second, y);
        m_box.X.set(left);
        m_box.Y.set(top);
        m_box.WIDTH.set(right - left);
        m_box.HEIGHT.set(bottom - top);
    }
    redraw();
}


bool wait_for_drawn_box(
    Logger& logger,
    VideoOverlay& overlay,
    ProControllerContext& context,
    BoxOption& box,
    BoxConfirmButton& button,
    Seconds timeout
){
    logger.info(
        "Waiting for the eye box: drag a box around the player's eye on the video, then "
        "press \"" + button.text() + "\". Going on with the box as it is in "
        + std::to_string(timeout.count() / 60) + " minutes.",
        COLOR_BLUE
    );
    button.ready();
    bool pressed = false;
    {
        BoxDrawSession session(overlay, box, COLOR_RED, "Player's eye");
        WallClock deadline = current_time() + timeout;
        WallClock next_nudge = current_time() + std::chrono::seconds(180);
        while (current_time() < deadline){
            if (button.pressed()){
                pressed = true;
                break;
            }
            context.wait_for(250ms);
            keep_awake_if_due(context, next_nudge, std::chrono::seconds(180));
        }
    }
    button.idle();

    ImageFloatBox drawn = box;
    logger.info(
        std::string(pressed ? "Using" : "No answer, so using") + " the eye box "
        + std::to_string(drawn.x) + ", " + std::to_string(drawn.y) + ", "
        + std::to_string(drawn.width) + ", " + std::to_string(drawn.height) + ".",
        COLOR_BLUE
    );
    return pressed;
}


}
}
}
