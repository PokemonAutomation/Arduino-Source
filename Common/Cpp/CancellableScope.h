/*  Cancellable Scope
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      A cancellable scope is a node with a tree. If "cancel()" is called on
 *  a scope, only the scope and all child scopes will be canceled. Parents are
 *  not affected.
 *
 *  This is used in nested async-cancel routines.
 *
 *  If the user stops the program, "cancel()" is called on the root node which
 *  will propagate down the entire tree.
 *
 *  If a subroutine cancels due to an inference trigger, it ends just that
 *  scope and passes control up to the parent.
 *
 *  The lifetime of a parent must entirely enclose that of the children and
 *  attached cancellables. This must hold even when an exception is thrown.
 *
 */

#ifndef PokemonAutomation_CancellableScope_H
#define PokemonAutomation_CancellableScope_H

#if 1
#include <exception>
#else
namespace std{
    class exception_ptr;
}
#endif

#include "Containers/Pimpl.h"
#include "Time.h"
#include "LifetimeSanitizer.h"

class UnitTestDatabase;
class ThreadPool;

namespace PokemonAutomation{

//  Unit tests.
void add_tests_CancellableScope(UnitTestDatabase& database, ThreadPool& pool);


class CancellableScope;



class Cancellable{
    Cancellable(const Cancellable&) = delete;
    void operator=(const Cancellable&) = delete;
public:
    struct CancelListener{
        virtual void on_cancellable_cancel(
            Cancellable& cancellable,
            std::exception_ptr reason
        ) = 0;
    };
    //  Add a listener. Returns true if this object was already cancelled at
    //  the moment of registration.
    //
    //  Registration is serialized with cancel(), so a cancel that lands
    //  after this call returns will always call the listener, and a cancel
    //  that landed before this call returns "true".
    //
    //  If "true" is returned, the listener was not registered and will
    //  never be called, so the caller must handle the cancellation itself.
    //  (Removing a listener that was never registered is a no-op.)
    //
    //  cancel() stores the cancellation under the lock and dispatches the
    //  listeners after releasing it, so a listener's callback never runs
    //  while this call holds the lock.
    [[nodiscard]] bool add_cancel_listener(CancelListener& listener);
    void remove_cancel_listener(CancelListener& listener) noexcept;


public:
    virtual ~Cancellable();

//    virtual std::string name() const{ return "Cancellable"; };

    CancellableScope* scope() const;

    bool cancelled() const noexcept;
    std::exception_ptr cancel_reason() const;

    //  Throw an exception if this object has been cancelled.
    //  If there is no exception, it throws OperationCancelledException.
    //  Otherwise, it throws the stored exception.
    void throw_if_cancelled() const;

    //  If object has not been cancelled, return false.
    //  If object has been cancelled with no exception, return true.
    //  If object has been cancelled with an exception, rethrow the exception.
    bool throw_if_cancelled_with_exception() const;

    //  Mark this object as cancelled, save the reason and call the cancel listeners.
    //  This doesn't stop a running thread by itself. The thread stops when it calls
    //  `throw_if_cancelled()`, which throws the reason.
    //  Returns true if it was already cancelled.
    virtual bool cancel(std::exception_ptr reason) noexcept;


protected:
    //  This class needs special handling for subclasses.
    //
    //    1. The constructors of all sub-classes should be protected except for
    //       the most-derived class.
    //
    //    2. The most-derived class must be marked final.
    //
    //    3. The most-derived class must call "attach()" at the end of its
    //       constructor.
    //
    //    4. The most-derived class must call "detach()" at the start of its
    //       destructor.
    //
    //  The moment you attach to a scope, the scope may call "cancel()" on you
    //  at any time - even before you are done constructing. Therefore you must
    //  not attach until you are done constructing.
    //
    //  Because "cancel()" can be called on you at any time, you must detach
    //  before you begin destructing.
    Cancellable();

    //  You must call last in the constructor of the most-derived subclass.
    void attach(CancellableScope& scope);

    //  You must call this first in the destructor of the most-derived subclass.
    void detach() noexcept;


private:
    CancellableScope* m_scope = nullptr;
    struct Data;
    Pimpl<Data> m_impl;
public:
    LifetimeSanitizer m_sanitizer;
};



class CancellableScope : public Cancellable{
public:
    virtual ~CancellableScope() override;

    //  Cancel this scope and everything attached to it, e.g. its child scopes.
    //  This function itself does not wait for anything to end. But if a thread is
    //  inside one of the wait functions below, that wait function stops waiting and
    //  throws the reason on that thread. Code that is not waiting keeps running
    //  until it calls a wait function or `throw_if_cancelled()`.
    //
    //  This function returns true if it was already cancelled. Returns false
    //  otherwise.
    virtual bool cancel(std::exception_ptr exception = nullptr) noexcept override;

    //  Wait for the given time or until this scope is cancelled.
    //  If this scope is cancelled before or during the wait, this function throws the reason.
    void wait_for(std::chrono::milliseconds duration);
    //  Wait until the given time or until this scope is cancelled.
    //  If this scope is cancelled before or during the wait, this function throws the reason.
    void wait_until(WallClock stop);
    //  Wait until this scope is cancelled.
    //  If this scope is cancelled before or during the wait, this function throws the reason.
    void wait_until_cancel();

protected:
    CancellableScope();

private:
    friend class Cancellable;
    void operator+=(Cancellable& cancellable);
    void operator-=(Cancellable& cancellable);

private:
    struct Data;
    Pimpl<Data> m_impl;
    LifetimeSanitizer m_sanitizer;
};



template <typename CancellableType>
class CancellableHolder final : public CancellableType{
public:
    //  Construct with no parent.
    template <class... Args>
    CancellableHolder(Args&&... args)
        : CancellableType(std::forward<Args>(args)...)
    {}

    //  Construct with a parent.
    template <class... Args>
    CancellableHolder(CancellableScope& parent, Args&&... args)
        : CancellableType(std::forward<Args>(args)...)
    {
        this->attach(parent);
    }

    virtual ~CancellableHolder(){
        this->detach();
    }
};






}
#endif
