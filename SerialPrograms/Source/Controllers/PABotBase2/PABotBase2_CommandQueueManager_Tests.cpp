/*  PABotBase2 Command Queue Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <semaphore>
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "PABotBase2_CommandQueueManager.h"
#include "PABotBase2_CommandQueueManager_Tests.h"

namespace PokemonAutomation{
namespace PABotBase2{
using namespace std::chrono_literals;

//  Exercise the same waiter as the public operations at both edges of
//  registration without timing loops or hooks on the command path.
class Test_CommandQueue final : public UnitTest{
    struct QuietLogger final : Logger{
        virtual void log(const std::string&, Color, LogLevel) override{}
    };

    struct MemoryLink final : ReliableStreamConnectionPushing{
        std::atomic<unsigned> sent{0};

        virtual void reliable_send_all_or_nothing(Cancellable*, const void*, size_t) override{
            sent++;
        }
        virtual bool reliable_send_all_or_nothing(Cancellable*, const void*, size_t, WallClock) override{
            sent++;
            return true;
        }
        virtual bool wait_for_pending(WallDuration) override{
            return true;
        }
    };

    struct Fixture{
        QuietLogger logger;
        CancellableHolder<CancellableScope> root;
        CancellableHolder<CancellableScope> scope;
        MemoryLink link;
        MessageLogger messages;
        CommandQueueManager queue{logger, root, link, messages};

        Fixture(){
            queue.set_command_queue_size(1);
            send(nullptr);
        }
        uint8_t send(Cancellable* cancellable){
            MessageHeader command{sizeof(MessageHeader), 0x80, 0};
            return queue.send_command(cancellable, command);
        }
        void finish(uint8_t id){
            Message_u32 message{{sizeof(Message_u32), PABB2_MESSAGE_OPCODE_CQ_COMMAND_FINISHED, id}, 100};
            queue.report_command_finished(message);
        }
    };

    struct CancelReason{};

    template <class ExceptionType = OperationCancelledException, class Function>
    static bool cancelled_by(Function&& function){
        try{
            function();
        }catch (const ExceptionType&){
            return true;
        }
        return false;
    }

public:
    using Scenario = UnitTestResult (*)(Fixture&);

    Test_CommandQueue(const std::string& name, Scenario scenario)
        : UnitTest("PABotBase2 CommandQueue - " + name)
        , m_scenario(scenario)
    {
        m_threads = scenario == cancel_operations ? 6 : 3;
    }

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        auto fixture = std::make_shared<Fixture>();
        auto test = std::make_shared<std::packaged_task<UnitTestResult()>>(
            [fixture, scenario = m_scenario]{ return scenario(*fixture); }
        );
        auto result = test->get_future();
        auto worker = std::make_unique<AsyncTask>(
            GlobalThreadPools::unlimited_normal().dispatch([test]{ (*test)(); })
        );
        if (result.wait_for(5s) != std::future_status::ready){
            //  Rescue a lost wake without changing the pending command or capacity.
            fixture->queue.m_cv.notify_all();
            if (result.wait_for(5s) != std::future_status::ready){
                //  A deadlocked AsyncTask would block in its destructor. Keep its
                //  self-contained fixture alive without blocking the test runner.
                worker.release();
                return "Queue deadlocked even after rescue.";
            }
            return "Queue failed to wake without a watchdog notification.";
        }
        return result.get();
    }

    static UnitTestResult already_cancelled(Fixture& f){
        f.scope.cancel();
        if (!cancelled_by([&]{ f.send(&f.scope); }) ||
            !cancelled_by([&]{ f.queue.wait_for_command_finish(&f.scope, 0); }) ||
            !cancelled_by([&]{ f.queue.wait_for_all(&f.scope); })
        ){
            return "An operation ignored an already cancelled scope.";
        }
        return f.link.sent == 1;
    }

    static UnitTestResult before_registration(Fixture& f){
        CommandQueueManager::Waiter waiter(f.queue, &f.scope);
        waiter.throw_if_cancelled();
        f.scope.cancel(std::make_exception_ptr(CancelReason{}));
        waiter.wait();
        return cancelled_by<CancelReason>([&]{ waiter.throw_if_cancelled(); });
    }

    template <bool teardown>
    static UnitTestResult during_dispatch(Fixture& f){
        struct Gate final : Cancellable::CancelListener{
            std::binary_semaphore started{0};
            std::binary_semaphore resume{0};
            virtual void on_cancellable_cancel(Cancellable&, std::exception_ptr) override{
                started.release();
                resume.acquire();
            }
        } gate;
        f.scope.add_cancel_listener(gate);
        AsyncTask cancel;
        bool caught = false;
        {
            CommandQueueManager::Waiter waiter(f.queue, &f.scope);
            waiter.wait();
            waiter.throw_if_cancelled();

            //  Pause dispatch on the listener immediately before the waiter.
            cancel = GlobalThreadPools::unlimited_normal().dispatch([&]{ f.scope.cancel(); });
            gate.started.acquire();
            if (!teardown){
                //  The queue callback must wait for us to enter the CV wait.
                gate.resume.release();
                waiter.wait();
                caught = cancelled_by([&]{ waiter.throw_if_cancelled(); });
            }
        }
        if (teardown){
            //  Dispatch must skip the listener that just went out of scope.
            gate.resume.release();
        }
        cancel.wait_and_rethrow_exceptions();
        f.scope.remove_cancel_listener(gate);
        return teardown || caught;
    }

    static UnitTestResult shared_scope(Fixture& f){
        std::binary_semaphore ready{0};
        bool caught = false;
        auto first = GlobalThreadPools::unlimited_normal().dispatch([&]{
            CommandQueueManager::Waiter waiter(f.queue, &f.scope);
            waiter.wait();
            ready.release();
            caught = cancelled_by([&]{
                while (true){
                    waiter.throw_if_cancelled();
                    waiter.wait();
                }
            });
        });
        ready.acquire();
        {
            //  Acquiring the queue lock proves the first waiter has slept.
            //  Removing a second registration must leave the first intact.
            CommandQueueManager::Waiter second(f.queue, &f.scope);
            second.wait();
        }
        f.scope.cancel();
        first.wait_and_rethrow_exceptions();
        return caught;
    }

    static UnitTestResult cancel_operations(Fixture& f){
        std::counting_semaphore<3> started{0};
        bool send_cancelled = false;
        bool one = false;
        bool all = false;
        auto& pool = GlobalThreadPools::unlimited_normal();
        auto sender = pool.dispatch([&]{
            started.release();
            send_cancelled = cancelled_by<CancelReason>([&]{ f.send(&f.scope); });
        });
        auto command = pool.dispatch([&]{
            started.release();
            one = cancelled_by<CancelReason>([&]{ f.queue.wait_for_command_finish(&f.scope, 0); });
        });
        auto drain = pool.dispatch([&]{
            started.release();
            all = cancelled_by<CancelReason>([&]{ f.queue.wait_for_all(&f.scope); });
        });
        for (size_t c = 0; c < 3; c++){
            started.acquire();
        }
        auto repeat = pool.dispatch([&]{ f.scope.cancel(std::make_exception_ptr(CancelReason{})); });
        f.scope.cancel(std::make_exception_ptr(CancelReason{}));
        repeat.wait_and_rethrow_exceptions();
        sender.wait_and_rethrow_exceptions();
        command.wait_and_rethrow_exceptions();
        drain.wait_and_rethrow_exceptions();
        if (!send_cancelled || !one || !all || !f.scope.cancel()){
            return "Cancellation did not reach every operation with its stored reason.";
        }
        return f.link.sent == 1;
    }

    static UnitTestResult completion(Fixture& f){
        std::binary_semaphore started{0};
        uint8_t next = 0;
        auto sender = GlobalThreadPools::unlimited_normal().dispatch([&]{
            started.release();
            next = f.send(&f.scope);
        });
        started.acquire();
        f.finish(0);
        sender.wait_and_rethrow_exceptions();
        if (next != 1 || f.link.sent != 2){
            return "Releasing capacity did not send exactly the next command.";
        }
        auto drain = GlobalThreadPools::unlimited_normal().dispatch([&]{
            started.release();
            f.queue.wait_for_all(nullptr);
        });
        started.acquire();
        f.finish(next);
        drain.wait_and_rethrow_exceptions();
        f.queue.wait_for_command_finish(&f.scope, next);
        f.scope.cancel();
        return true;
    }

    static UnitTestResult shutdown(Fixture& f){
        std::binary_semaphore started{0};
        bool caught = false;
        auto worker = GlobalThreadPools::unlimited_normal().dispatch([&]{
            started.release();
            caught = cancelled_by<CancelReason>([&]{ f.queue.wait_for_all(nullptr); });
        });
        started.acquire();
        f.root.cancel(std::make_exception_ptr(CancelReason{}));
        worker.wait_and_rethrow_exceptions();
        return caught && f.link.sent == 1;
    }

private:
    Scenario m_scenario;
};

void add_tests_CommandQueue(UnitTestDatabase& database){
    database.add<Test_CommandQueue>("already cancelled", Test_CommandQueue::already_cancelled);
    database.add<Test_CommandQueue>("cancel before registration", Test_CommandQueue::before_registration);
    database.add<Test_CommandQueue>("cancel before sleep", Test_CommandQueue::during_dispatch<false>);
    database.add<Test_CommandQueue>("teardown during cancellation", Test_CommandQueue::during_dispatch<true>);
    database.add<Test_CommandQueue>("shared scope cleanup", Test_CommandQueue::shared_scope);
    database.add<Test_CommandQueue>("cancel send and completion waits", Test_CommandQueue::cancel_operations);
    database.add<Test_CommandQueue>("capacity and completion", Test_CommandQueue::completion);
    database.add<Test_CommandQueue>("shutdown with null scope", Test_CommandQueue::shutdown);
}

}
}
