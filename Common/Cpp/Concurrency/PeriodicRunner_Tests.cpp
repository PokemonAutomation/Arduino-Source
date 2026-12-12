/*  Periodic Runner Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "PeriodicRunner_Tests.h"
#include "PeriodicRunner.h"
#include <atomic>
#include <chrono>
#include <thread>

using namespace std::chrono_literals;

namespace PokemonAutomation{


class Test_PeriodicRunner_SkipMissedSlots : public UnitTest{
public:
    Test_PeriodicRunner_SkipMissedSlots()
        : UnitTest("Common::PeriodicRunner - skip_missed_slots jumps past the backlog")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        const WallClock base{};  //  The epoch; the values are relative.
        const WallDuration period(500000000LL);  //  500 ms.

        //  The next slot is in the future: leave it alone.
        if (PeriodicRunner::skip_missed_slots(base + period, base + period / 2, period) != base + period){
            return UnitTestResult("A slot in the future was moved.");
        }
        //  Exactly on time: move exactly one period forward, so the slot is
        //  not fired twice in a row.
        if (PeriodicRunner::skip_missed_slots(base + period, base + period, period) != base + 2 * period){
            return UnitTestResult("A slot exactly at now was not moved one period forward.");
        }
        //  A hair late: still one period forward.
        if (PeriodicRunner::skip_missed_slots(
                base + period, base + period + period / 100, period
        ) != base + 2 * period){
            return UnitTestResult("A slot a hair in the past was not moved one period forward.");
        }
        //  Behind by several periods: jump to the first slot after the newest
        //  one in the past, keeping the grid alignment.
        if (PeriodicRunner::skip_missed_slots(
                base + period, base + 5 * period + period / 10, period
        ) != base + 6 * period){
            return UnitTestResult("A schedule behind by several periods did not jump to the next future slot.");
        }
        //  Degenerate period: never move (and never divide by zero).
        if (PeriodicRunner::skip_missed_slots(base + period, base + 100 * period, WallDuration::zero()) != base + period){
            return UnitTestResult("A zero period moved the slot.");
        }
        return true;
    }
};



class Test_PeriodicRunner_FiresOnSchedule : public UnitTest{
    //  The first fire is one period after registration, then the cadence
    //  continues; this just checks the normal cadence still happens.
    class Counter : public PeriodicRunner::Runnable{
    public:
        Counter(std::atomic<int64_t>& counter)
            : m_counter(counter)
        {}
        void run() noexcept override{
            ++m_counter;
        }
    private:
        std::atomic<int64_t>& m_counter;
    };

public:
    Test_PeriodicRunner_FiresOnSchedule()
        : UnitTest("Common::PeriodicRunner - runnables keep firing on schedule")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::atomic<int64_t> count{0};
        Counter runnable(count);
        {
            PeriodicRunner runner;
            runner.add_runnable(runnable, 50ms);
            std::this_thread::sleep_for(400ms);
            runner.stop();
        }
        //  The first fire is one period after registration, then roughly every
        //  50 ms: expect at least a few, and not an unbounded storm (a stall
        //  can only add catch-up fires, and skip_missed_slots bounds them).
        const int64_t n = count.load();
        if (n < 3){
            return UnitTestResult("The runnable fired too few times: " + std::to_string(n));
        }
        if (n > 100){
            return UnitTestResult("The runnable fired too many times: " + std::to_string(n));
        }
        return true;
    }
};



class Test_PeriodicRunner_FirstRunScheduled : public UnitTest{
    //  Registration schedules the first run one period out instead of running
    //  immediately, and edit_duration() reschedules even an idle runnable.
    class Counter : public PeriodicRunner::Runnable{
    public:
        Counter(std::atomic<int64_t>& counter)
            : m_counter(counter)
        {}
        void run() noexcept override{
            ++m_counter;
        }
    private:
        std::atomic<int64_t>& m_counter;
    };

public:
    Test_PeriodicRunner_FirstRunScheduled()
        : UnitTest("Common::PeriodicRunner - first run is scheduled, not immediate")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::atomic<int64_t> count{0};
        Counter runnable(count);
        {
            PeriodicRunner runner;
            runner.add_runnable(runnable, std::chrono::seconds(5));
            std::this_thread::sleep_for(100ms);
            if (count.load() != 0){
                return UnitTestResult("add_runnable ran the runnable before its period elapsed.");
            }
            //  edit_duration reschedules an idle runnable: the next run should
            //  land one period from the edit.
            runner.edit_duration(runnable, 100ms);
            std::this_thread::sleep_for(400ms);
            if (count.load() < 1){
                return UnitTestResult("edit_duration did not reschedule an idle runnable.");
            }
            runner.stop();
        }
        return true;
    }
};



class Test_PeriodicRunner_TriggerRunNow : public UnitTest{
    //  trigger_run_now schedules an immediate run for an idle runnable; a
    //  runnable that is already running is left alone.
    class Counter : public PeriodicRunner::Runnable{
    public:
        Counter(std::atomic<int64_t>& counter)
            : m_counter(counter)
        {}
        void run() noexcept override{
            ++m_counter;
        }
    private:
        std::atomic<int64_t>& m_counter;
    };

public:
    Test_PeriodicRunner_TriggerRunNow()
        : UnitTest("Common::PeriodicRunner - trigger_run_now runs an idle runnable now")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::atomic<int64_t> count{0};
        Counter runnable(count);
        {
            PeriodicRunner runner;
            //  A period far out: the only way this runs soon is the trigger.
            runner.add_runnable(runnable, std::chrono::hours(1));
            std::this_thread::sleep_for(100ms);
            if (count.load() != 0){
                return UnitTestResult("The runnable ran before its period or the trigger.");
            }
            runner.trigger_run_now(runnable);
            std::this_thread::sleep_for(300ms);
            if (count.load() < 1){
                return UnitTestResult("trigger_run_now did not run the idle runnable.");
            }
            runner.stop();
        }
        return true;
    }
};



void add_tests_PeriodicRunner(UnitTestDatabase& database){
    database.add<Test_PeriodicRunner_SkipMissedSlots>();
    database.add<Test_PeriodicRunner_FiresOnSchedule>();
    database.add<Test_PeriodicRunner_FirstRunScheduled>();
    database.add<Test_PeriodicRunner_TriggerRunNow>();
}



}