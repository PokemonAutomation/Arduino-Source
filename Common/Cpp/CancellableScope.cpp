/*  Cancellable Scope
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <exception>
#include <set>
#include <atomic>
#include <stdexcept>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Concurrency/ThreadPool.h"
#include "Containers/Pimpl.tpp"
#include "Concurrency/SpinLock.h"
#include "Exceptions.h"
#include "ListenerSet.h"
#include "TestRunners/UnitTestDatabase.h"
#include "CancellableScope.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{


struct Cancellable::Data{
    Data()
        : cancelled(false)
    {}
    std::atomic<bool> cancelled;
    mutable SpinLock lock;
    std::exception_ptr cancel_reason;
    ListenerSet<Cancellable::CancelListener> m_listeners;
};


bool Cancellable::add_cancel_listener(CancelListener& listener){
    //  Serialize with cancel(): both hold this write lock while cancel()
    //  stores "cancelled" and calls the listeners. That way a cancel either
    //  calls the listener (added first), or the caller sees "cancelled"
    //  here and gets "true" back (cancelled first).
    Data& data(*m_impl);
    WriteSpinLock lg(data.lock);
    m_impl->m_listeners.add(listener);
    //  The lock orders this load against cancel()'s store.
    return data.cancelled.load(std::memory_order_relaxed);
}
void Cancellable::remove_cancel_listener(CancelListener& listener) noexcept{
    m_impl->m_listeners.remove(listener);
}


Cancellable::Cancellable()
    : m_impl(CONSTRUCT_TOKEN)
{
//    cout << "Constructing: " << this << endl;
}
Cancellable::~Cancellable(){
    detach();
//    cout << "Deleting: " << this << endl;
}
CancellableScope* Cancellable::scope() const{
    auto scope_check = m_sanitizer.check_scope();
    return m_scope;
}
bool Cancellable::cancelled() const noexcept{
    auto scope_check = m_sanitizer.check_scope();
    return m_impl->cancelled.load(std::memory_order_acquire);
}
std::exception_ptr Cancellable::cancel_reason() const{
    auto scope_check = m_sanitizer.check_scope();
    ReadSpinLock lg(m_impl->lock);
    return m_impl->cancel_reason;
}
bool Cancellable::cancel(std::exception_ptr reason) noexcept{
    auto scope_check = m_sanitizer.check_scope();
    Data& data(*m_impl);
    WriteSpinLock lg(data.lock);
    if (reason && !data.cancel_reason){
        data.cancel_reason = std::move(reason);
    }
    if (data.cancelled.load(std::memory_order_relaxed)){
        return true;
    }
    data.cancelled.store(true, std::memory_order_release);
//    if (data.cancelled.exchange(true, std::memory_order_relaxed)){
//        return true;
//    }
    if (!m_impl->m_listeners.empty()){
        m_impl->m_listeners.run_method(
            &CancelListener::on_cancellable_cancel,
            *this,
            data.cancel_reason
        );
    }
    return false;
}
void Cancellable::throw_if_cancelled() const{
    auto scope_check = m_sanitizer.check_scope();
    const Data& data(*m_impl);
    if (!data.cancelled.load(std::memory_order_acquire)){
        return;
    }
    ReadSpinLock lg(data.lock);
    if (data.cancel_reason){
        std::rethrow_exception(data.cancel_reason);
    }else{
        throw OperationCancelledException();
    }
}
bool Cancellable::throw_if_cancelled_with_exception() const{
    auto scope_check = m_sanitizer.check_scope();
    const Data& data(*m_impl);
    if (!data.cancelled.load(std::memory_order_acquire)){
        return false;
    }
    ReadSpinLock lg(data.lock);
    if (data.cancel_reason){
        std::rethrow_exception(data.cancel_reason);
    }
    return true;
}
void Cancellable::attach(CancellableScope& scope){
    auto scope_check = m_sanitizer.check_scope();
    m_scope = &scope;
    scope += *this;
}
void Cancellable::detach() noexcept{
    auto scope_check = m_sanitizer.check_scope();
    if (m_scope){
        *m_scope -= *this;
    }
}





struct CancellableScope::Data{
    std::set<Cancellable*> children;

    Mutex lock;
    ConditionVariable cv;
};



CancellableScope::CancellableScope()
    : m_impl(CONSTRUCT_TOKEN)
{}
CancellableScope::~CancellableScope(){
    detach();
}
bool CancellableScope::cancel(std::exception_ptr exception) noexcept{
    //  Mark this scope as cancelled. If it already was, there is nothing left to do.
    if (Cancellable::cancel(exception)){
        return true;
    }
    Data& data(*m_impl);
    std::lock_guard lg(data.lock);
    //  Cancel everything attached to this scope. Child scopes do the same with theirs.
    for (Cancellable* child : data.children){
//        cout << "Canceling: " << child << endl;
//        cout << "Canceling: " << child->name() << endl;
        auto scope_check = child->m_sanitizer.check_scope();
        child->cancel(exception);
    }
//    cout << "Done Canceling" << endl;
    data.children.clear();
    //  Wake the threads that wait on this scope, e.g. in `wait_for()`.
    data.cv.notify_all();
    return false;
}
void CancellableScope::wait_for(std::chrono::milliseconds duration){
    auto scope_check = m_sanitizer.check_scope();
    wait_until(current_time() + duration);
}
void CancellableScope::wait_until(WallClock stop){
    auto scope_check = m_sanitizer.check_scope();
    throw_if_cancelled();
    Data& data(*m_impl);
    {
        std::unique_lock<Mutex> lg(data.lock);
        data.cv.wait_until(
            lg, stop,
            [this, stop]{
                return current_time() >= stop || cancelled();
            }
        );
    }
    throw_if_cancelled();
}
void CancellableScope::wait_until_cancel(){
    auto scope_check = m_sanitizer.check_scope();
    throw_if_cancelled();
    Data& data(*m_impl);
    {
        std::unique_lock<Mutex> lg(data.lock);
        data.cv.wait(
            lg,
            [this]{
                return cancelled();
            }
        );
    }
    throw_if_cancelled();
}
void CancellableScope::operator+=(Cancellable& cancellable){
//    cout << "Attaching: " << &cancellable << endl;
    auto scope_check = m_sanitizer.check_scope();
    Data& data(*m_impl);
    std::lock_guard<Mutex> lg(data.lock);
    throw_if_cancelled();
    data.children.insert(&cancellable);
}
void CancellableScope::operator-=(Cancellable& cancellable){
//    cout << "Detaching: " << &cancellable << endl;
    auto scope_check = m_sanitizer.check_scope();
    Data& data(*m_impl);
    std::lock_guard<Mutex> lg(data.lock);
    data.children.erase(&cancellable);
}




namespace{



//
//  A listener that just counts how many times it was called.
//
struct TestCancelListener final : public Cancellable::CancelListener{
    std::atomic<int> calls{0};

    void on_cancellable_cancel(Cancellable&, std::exception_ptr) override{
        calls.fetch_add(1, std::memory_order_relaxed);
    }
};



//
//  Collects the first failure of a test so the test can report one message.
//
class Checker{
public:
    bool ok() const{
        return m_error.empty();
    }
    const std::string& error() const{
        return m_error;
    }
    void expect(bool cond, std::string message){
        if (!cond && m_error.empty()){
            m_error = std::move(message);
        }
    }

private:
    std::string m_error;
};



} //  anonymous namespace



//
//  A listener registered on an already-cancelled object is never called, and
//  "add_cancel_listener()" returns true. A listener registered before the
//  cancel is called exactly once.
//
class Test_Cancellable_AddCancelOrdering final : public UnitTest{
public:
    Test_Cancellable_AddCancelOrdering()
        : UnitTest("Common::Cancellable - add/cancel ordering")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        Checker c;

        //  Register first, cancel second: the listener fires exactly once.
        {
            CancellableHolder<CancellableScope> cancellable;
            TestCancelListener listener;
            c.expect(
                !cancellable.add_cancel_listener(listener),
                "add_cancel_listener() should return false on a fresh Cancellable"
            );
            c.expect(!cancellable.cancel(), "the first cancel() should return false");
            c.expect(listener.calls.load() == 1, "the listener should have been called once");
            c.expect(cancellable.cancel(), "a second cancel() should return true");
            c.expect(listener.calls.load() == 1, "the listener should not be called again");
        }

        //  Cancel first, register second: the listener never fires and the
        //  call returns true.
        {
            CancellableHolder<CancellableScope> cancellable;
            cancellable.cancel(std::make_exception_ptr(std::runtime_error("boom")));
            TestCancelListener listener;
            c.expect(
                cancellable.add_cancel_listener(listener),
                "add_cancel_listener() should return true once cancelled"
            );
            c.expect(listener.calls.load() == 0, "the listener should never be called");
            cancellable.remove_cancel_listener(listener);
        }

        if (!c.ok()){
            return UnitTestResult(c.error());
        }
        return true;
    }
};



//
//  Stress: race "cancel()" against "add_cancel_listener()" on two pool
//  threads. The guarantee: every registration either returns true (the
//  listener is never called) or gets its listener called by the cancel -
//  never both, and never neither.
//
class Test_Cancellable_AddRacesCancel final : public UnitTest{
    ThreadPool& m_pool;

public:
    static constexpr int ITERATIONS = 2000;

    Test_Cancellable_AddRacesCancel(ThreadPool& pool)
        : UnitTest("Common::Cancellable - add races cancel")
        , m_pool(pool)
    {
        m_threads = 2;
    }

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        Checker c;
        for (int i = 0; i < ITERATIONS && c.ok(); i++){
            CancellableHolder<CancellableScope> cancellable;
            TestCancelListener listener;
            std::atomic<bool> added{false};
            AsyncTask adder = m_pool.dispatch([&]{
                added.store(cancellable.add_cancel_listener(listener), std::memory_order_release);
            });
            AsyncTask canceller = m_pool.dispatch([&]{
                cancellable.cancel();
            });
            adder.wait_and_rethrow_exceptions();
            canceller.wait_and_rethrow_exceptions();
            bool was_cancelled = added.load(std::memory_order_acquire);
            int calls = listener.calls.load(std::memory_order_acquire);
            if (was_cancelled){
                c.expect(
                    calls == 0,
                    "the listener should not be called when add_cancel_listener() returns true"
                );
            }else{
                c.expect(
                    calls == 1,
                    "the listener should be called exactly once when add_cancel_listener() returns false"
                );
            }
            cancellable.remove_cancel_listener(listener);
        }

        if (!c.ok()){
            return UnitTestResult(c.error());
        }
        return true;
    }
};



void add_tests_CancellableScope(UnitTestDatabase& database, ThreadPool& pool){
    database.add<Test_Cancellable_AddCancelOrdering>();
    database.add<Test_Cancellable_AddRacesCancel>(pool);
}


}
