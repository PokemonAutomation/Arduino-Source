/*  Periodic Runner
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_PeriodicRunner_H
#define PokemonAutomation_PeriodicRunner_H

#include <map>
#include "Common/Cpp/Time.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/AsyncTask.h"

namespace PokemonAutomation{



class PeriodicRunner{
public:
    struct Runnable{
        virtual void run() noexcept = 0;
    };


public:
    PeriodicRunner();
    ~PeriodicRunner();

    void stop();

    //  Schedules `runnable` to run immediately. Does nothing if it is already
    //  running: the run in progress finishes on its own shortly.
    void trigger_run_now(Runnable& runnable) noexcept;

    //  Runs `runnable` every `period`. The first run is scheduled `period`
    //  from now; registration does not run the runnable. A caller that wants
    //  an immediate run can do it manually.
    void add_runnable(Runnable& runnable, WallDuration period);
    void remove_runnable(Runnable& runnable) noexcept;
    //  Changes `period` and schedules the next run `period` from now, whether
    //  or not the runnable is running right now. Safe to call from inside
    //  `run()`.
    void edit_duration(Runnable& runnable, WallDuration period) noexcept;

    //  If the slot after the one being fired is already in the past, the
    //  runner has fallen behind (a suspend, or a runnable that overruns its
    //  period), and the missed slots between here and now would otherwise be
    //  replayed back-to-back to catch up. Returns the first slot after the
    //  newest one in the past, so a stalled schedule resumes from the future
    //  instead of playing out its backlog. `next` is only moved forward.
    static WallClock skip_missed_slots(WallClock next, WallClock now, WallDuration period) noexcept;


private:
    void thread_body();


private:
    struct Entry{
        WallDuration period;
        WallClock next;
        bool busy;

        Entry(WallDuration p_period)
            : period(p_period)
            , next(current_time())
            , busy(false)
        {}
    };
    void update_next(
        std::multimap<WallClock, std::map<Runnable*, Entry>::iterator>::iterator schedule_iter,
        WallClock next_run_time
    ) noexcept;

    Mutex m_lock;
    ConditionVariable m_cv;

    std::map<Runnable*, Entry> m_runnables;
    std::multimap<WallClock, std::map<Runnable*, Entry>::iterator> m_schedule;

    bool m_stopping;
    AsyncTask m_thread;
};




}
#endif
