/*  GUI Thread Heartbeat
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_CommonFramework_GuiThreadHeartbeat_H
#define PokemonAutomation_CommonFramework_GuiThreadHeartbeat_H

#include <QObject>
#include <QTimer>
#include "Common/Cpp/Time.h"
#include "CommonFramework/Tools/StatAccumulator.h"

namespace PokemonAutomation{

//  Watches the GUI thread's event loop. A timer fires every 100 ms; any time
//  beyond that period is event-loop latency, i.e. time the GUI thread spent
//  busy or blocked instead of processing events. Every queued GUI task waits
//  behind that latency, including the QQuickWidget backend's queued display
//  deliveries, so this catches GUI-thread stalls from any source.
//
//  Stats are reported to the global logger periodically, in the same manner
//  as the ConvertFrame stats.
//
//  Construct on the GUI thread.
class GuiThreadHeartbeat : public QObject{
public:
    explicit GuiThreadHeartbeat(QObject* parent = nullptr);

private:
    void tick();

private:
    QTimer m_timer;
    WallClock m_last_tick;
    PeriodicStatsReporterI32 m_stats;
};




}
#endif