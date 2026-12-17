/*  GUI Thread Heartbeat
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <QTimer>
#include "Common/Cpp/Time.h"
#include "CommonFramework/Logging/Logger.h"
#include "GuiThreadHeartbeat.h"

namespace PokemonAutomation{

namespace{

//  How often the heartbeat fires. The period itself is not latency; only the
//  time beyond it is.
constexpr Milliseconds HEARTBEAT_INTERVAL = Milliseconds(100);

}


GuiThreadHeartbeat::GuiThreadHeartbeat(QObject* parent)
    : QObject(parent)
    , m_last_tick(current_time())
    , m_stats("GUI Event Loop", "ms", 1000, std::chrono::seconds(10))
{
    m_timer.setInterval(HEARTBEAT_INTERVAL);
    connect(&m_timer, &QTimer::timeout, this, [this]{ tick(); });
    m_timer.start();
}

void GuiThreadHeartbeat::tick(){
    WallClock now = current_time();
    WallClock::duration elapsed = now - m_last_tick;
    m_last_tick = now;

    //  Time beyond the timer period: the event loop was not running.
    WallClock::duration slip = std::max(elapsed - HEARTBEAT_INTERVAL, WallClock::duration::zero());
    uint32_t slip_us = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(slip).count();
    m_stats.report_data(global_logger_tagged(), slip_us);
}




}