/*  PABotBase2 Command Queue Cancellation Race Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <thread>
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/StreamConnections/PushingStreamConnections.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "Common/PABotBase2/PABotBase2CC_MessageDumper.h"
#include "PABotBase2_CommandQueueManager.h"
#include "PABotBase2_CommandQueueCancelRace_Tests.h"

namespace PokemonAutomation{
namespace PABotBase2{
using namespace std::chrono_literals;

//
//  Two waiters on the same queue and the same cancellable, and a cancel that
//  dispatches while the second waiter is still starting. The cancel's
//  listeners and the queue's own cancellation checks take both the
//  Cancellable's internal lock and the queue lock, in opposite orders
//  depending on the path, so a deadlock here means the lock ordering is not
//  safe. A gate listener holds the cancel's dispatch open until the second
//  waiter has started, which forces the interleaving.
//
class Test_CommandQueueCancelRace final : public UnitTest{
    ThreadPool& m_pool;

public:
    Test_CommandQueueCancelRace(ThreadPool& pool)
        : UnitTest("PABotBase2::CommandQueue - cancel dispatch racing a waiter")
        , m_pool(pool)
    {
        m_threads = 3;
    }

    struct QuietLogger final : Logger{
        virtual void log(const std::string&, Color, LogLevel) override{}
    };

    struct MemoryLink final : ReliableStreamConnectionPushing{
        virtual void reliable_send_all_or_nothing(Cancellable*, const void*, size_t) override{}
        virtual bool reliable_send_all_or_nothing(Cancellable*, const void*, size_t, WallClock) override{
            return true;
        }
        virtual bool wait_for_pending(WallDuration) override{
            return true;
        }
    };

    struct GateListener final : Cancellable::CancelListener{
        std::atomic<bool> release{false};

        virtual void on_cancellable_cancel(Cancellable&, std::exception_ptr) override{
            //  Hold the cancel's dispatch open until released.
            while (!release.load(std::memory_order_acquire)){
                std::this_thread::sleep_for(1ms);
            }
        }
    };

    struct Fixture{
        QuietLogger quiet;
        CancellableHolder<CancellableScope> root;
        MemoryLink link;
        MessageLogger messages;
        CommandQueueManager queue{quiet, root, link, messages};
        CancellableHolder<CancellableScope> cancellable;
        GateListener gate;

        Fixture(){
            queue.set_command_queue_size(1);
            //  Fill the queue so wait_for_all() and send_command() have to wait.
            MessageHeader prefill{sizeof(MessageHeader), 0x80, 0};
            queue.send_command(nullptr, prefill);
        }
    };

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        //  Heap-allocated: if the race deadlocks, the stuck threads hold locks
        //  that destroying the fixture would wait on, so the failure path
        //  intentionally leaks it and reports instead.
        std::unique_ptr<Fixture> owned = std::make_unique<Fixture>();
        Fixture& fx = *owned;

        //  Registered first, so the cancel dispatches the gate (which blocks)
        //  before the queue's own listener.
        if (fx.cancellable.add_cancel_listener(fx.gate)){
            return UnitTestResult("The cancellable was cancelled before the gate listener was registered.");
        }

        std::promise<void> done_a0, done_a2, done_b;

        //  Waiter 1: registers the queue as a listener and waits.
        AsyncTask a0 = m_pool.dispatch([&]{
            try{
                fx.queue.wait_for_all(&fx.cancellable);
            }catch (...){}
            done_a0.set_value();
        });

        //  Let waiter 1 register and get to sleep.
        std::this_thread::sleep_for(300ms);

        //  Cancel: stores the cancellation, then dispatches and blocks in
        //  the gate.
        AsyncTask b = m_pool.dispatch([&]{
            fx.cancellable.cancel();
            done_b.set_value();
        });
        std::this_thread::sleep_for(100ms);

        //  Waiter 2: starts while the cancel's dispatch is held open. It may
        //  block on the Cancellable's lock in its cancellation check while
        //  holding the queue lock, which the dispatch needs for the first
        //  waiter's wake-up.
        MessageHeader command{sizeof(MessageHeader), 0x80, 0};
        AsyncTask a2 = m_pool.dispatch([&]{
            try{
                fx.queue.send_command(&fx.cancellable, command);
            }catch (...){}
            done_a2.set_value();
        });
        std::this_thread::sleep_for(300ms);

        //  Release the cancel dispatch. Everything must finish; a deadlock
        //  shows up as the waits below timing out.
        fx.gate.release.store(true, std::memory_order_release);

        std::future<void> futures[3] = {
            done_a0.get_future(), done_a2.get_future(), done_b.get_future()
        };
        for (std::future<void>& fut : futures){
            if (fut.wait_for(10s) != std::future_status::ready){
                //  Deadlock: the stuck threads hold locks that destroying the
                //  fixture or the task handles would wait on. Leak them and
                //  report instead.
                std::unique_ptr<AsyncTask[]> leaked_tasks = std::make_unique<AsyncTask[]>(3);
                leaked_tasks[0] = std::move(a0);
                leaked_tasks[1] = std::move(b);
                leaked_tasks[2] = std::move(a2);
                owned.release();
                leaked_tasks.release();
                return UnitTestResult("Deadlock: a waiter did not finish after the cancel dispatch was released.");
            }
        }
        return true;
    }
};


void add_tests_CommandQueueCancelRace(UnitTestDatabase& database, ThreadPool& pool){
    database.add<Test_CommandQueueCancelRace>(pool);
}


}
}