/*  Program Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      ProgramSession represents the real-time state of a program.
 *
 *  It starts and stops the program, runs it on its own thread, and holds what
 *  all programs have in common: the state, the stats, and how the last run ended.
 *
 *  The state changes like this:
 *      STOPPED -> RUNNING              `start_program()`
 *      RUNNING -> STOPPING             `stop_program()`, or closing the panel
 *      RUNNING or STOPPING -> STOPPED  `run_program()`, when the run is over
 *
 *  Each kind of program has a child class that says how to run it:
 *    - `ComputerProgramSession`: programs that don't use a console.
 *    - `ConsoleProgramSession`: programs for one console.
 *    - `MultiConsoleProgramSession`: programs for several consoles.
 *
 *  As with all "Session" classes, this class is fully thread-safe and is
 *  not responsible for any UI. UI classes must attach themselves to a
 *  session to receive updates.
 *
 */

#ifndef PokemonAutomation_CommonFramework_ProgramSession_H
#define PokemonAutomation_CommonFramework_ProgramSession_H

#include <atomic>
#include <vector>
#include <string>
#include "Common/Cpp/Logging/TaggedLogger.h"
#include "Common/Cpp/Time.h"
#include "Common/Cpp/ListenerSet.h"
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "CommonFramework/Globals.h"
//#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/Panels/ProgramDescriptor.h"
#include "CommonFramework/Tools/ProgramEnvironment.h"
// #include "CommonFramework/ResourceDownload/ProgramMissingResourceTracker.h"
#include "Integrations/ProgramTrackerInterfaces.h"

namespace PokemonAutomation{

class StatsTracker;
class CancellableScope;
class ProgramDescriptor;
class ResourceDownload;

//  What `find_missing_resources()` found.
struct RequiredResourceResult{
    //  The resources that are missing. The app would download them automatically after starting the program,
    //  before it runs the automation code.
    std::vector<std::string> missing_resources;
    //  True if a resource is newer than this version of the app expects. The
    //  user should upgrade the app.
    bool requires_upgrade = false;
};




class ProgramSession : public TrackableProgram{
public:
    //  Inherit this listener to implement callback functions to attach to the program session.
    //  Note that the program thread or the resource download thread can call those callback functions.
    //  Ensure the functions are thread safe.
    //  Those callback functions are usually called inside a lock that ensures thread-safety of the
    //  program session. So ensure those functions are executed quickly.
    //
    //  Since several threads use a `ProgramSession` at once, a mutex, `m_lock`,
    //  is used on critical regions. The calling thread may hold this mutex while it
    //  calls the listener, so the listener must:
    //    - Return quickly. Other threads may be waiting for their turn.
    //    - Not call functions that wait for the mutex to create a deadlock.
    struct Listener{
        //  Will be called by the session thread that manages the program thread when the program state is changed.
        virtual void state_change(ProgramState state) = 0;
        //  Will be called by the program thread when there is a stats update.
        //  Either `current_stats` and `historical_stats` can be null if there are no such stats.
        virtual void stats_update(const StatsTracker* current_stats, const StatsTracker* historical_stats) = 0;
        //  Will be called when there is an error to show to the user: by the program thread when an error occurred
        //  while running the program, or by the UI thread when the program could not be started or stopped.
        virtual void error(const std::string& message) = 0;
        //  Will be called when there is an error in resource downloading.
        virtual void download_error(const std::string& message) = 0;
        //  Will be called when a download that the program needs has started.
        virtual void download_added(std::shared_ptr<ResourceDownload> download_ptr) = 0;
        //  Will be called when no download is left, whether they succeeded or not.
        virtual void all_downloads_done() = 0;
        //  Will be called by the program thread when a run has ended, with how it ended.
        //  The state is already STOPPED. Each run calls this once.
        virtual void outcome_determined(const LastProgramOutcome& outcome){}
    };

    //  You can add and remove a listener at any time, also while the program runs.
    //  Every listener must be removed before this session can be destroyed: the
    //  destructor waits for that.
    void add_listener(Listener& listener);
    void remove_listener(Listener& listener);


public:
    //  Setup

    //  Given what the program is (its name, stats, needed resources, etc.), load
    //  the stats of its past runs. This doesn't start the program.
    ProgramSession(const ProgramDescriptor& descriptor);

    //  Before the child-most class begins destruction, you must first:
    //   1. Stop the program.
    //   2. Join the program thread.
    //
    //  This waits until all listeners are removed. A thread that waits for the
    //  outcome of a run needs a moment to remove its listener after the run ends.
    virtual ~ProgramSession();

    const ProgramDescriptor& descriptor() const{ return m_descriptor; }
    Logger& logger(){ return m_logger; }


public:
    //  Getters

    //  The program's unique name, e.g. "PokemonSV:EggAutonomous".
    virtual const std::string& identifier() const override final;
    virtual ProgramState current_state() const override final{ return m_state.load(std::memory_order_relaxed); }
    //  The stats of the current or last run as text, or empty if there are none.
    virtual std::string current_stats() const override final;
    //  The totals of the past runs as text, or empty if there are none.
    std::string historical_stats() const;
    //  When the program was last started, or stopped with `stop_program()`.
    //  A program that ends by itself doesn't change this.
    virtual WallClock last_state_change() const final;
    //  The state and how the last run ended, read together under the lock.
    //  The outcome is NO_OUTCOME before the first run and during a run.
    virtual ProgramState state_and_last_outcome(LastProgramOutcome& last_outcome) const override final;


public:
    //  Program Control

    //  Start the program on a new thread. Return an empty string on success, before the program thread is fully started.
    //  Return an error message if the program is already running or its settings are invalid.
    virtual std::string start_program() override final;
    //  Cancel the program and wait until its code has ended. Return an empty string before the
    //  stats are saved, so the state may still be STOPPING for a moment.
    //  Return an error message if it is not running.
    virtual std::string stop_program() override final;


protected:
    //  Getters for the child classes

    //  Temporary for migration.
    StatsTracker* current_stats_tracker(){ return m_current_stats.get(); }
    const StatsTracker* historical_stats_tracker() const{ return m_historical_stats.get(); }

    //  The lock that guards the state. Child classes hold it to make sure that the
    //  program doesn't start or stop while they, e.g., restore its settings.
    Mutex& program_lock() const{ return m_lock; }


protected:
    //  How to run this kind of program. `run_program()` calls these.

    //  Make what the program works with, e.g. its consoles and stats.
    virtual std::unique_ptr<ProgramEnvironment> make_env(const ProgramInfo& program_info) = 0;
    //  Run the program's own code. Return when it is done. Throw if it fails or
    //  is cancelled.
    virtual void internal_run_program(ProgramEnvironment& env) = 0;

//    virtual void restore_defaults(){ return; }

public:
    //  Other classes call these to tell the listeners that something happened.

    //  Called by `ProgramEnvironment::update_stats()` when the running program has
    //  changed its stats.
    void report_stats_changed();
    //  Called by the UI when the program could not be started or stopped, e.g.
    //  because a setting is invalid. `ProgramSession` also calls it when a run fails.
    void report_error(const std::string& message);
    //  Called by `ProgramMissingResourceTracker` when a download failed.
    void report_download_error(const std::string& message);


protected:
    //  Return what is wrong with the program's settings, or an empty string if it
    //  can start. Called under the lock.
    virtual std::string check_validity() const{ return ""; }

    //  Cancel the program if it is running, and wait until its code has ended.
    //  Child classes call this before they destroy what the program uses, e.g. its
    //  consoles. Unlike `stop_program()`, this also waits if the program is already
    //  stopping, and it is not an error if the program is not running.
    void cancel_and_wait_for_finish();

    //  Wait until the program's thread has ended. The state must be STOPPED if you
    //  hold the lock. Otherwise the thread can't get the lock to finish.
    void join_program_thread() noexcept;

private:
    //  Everything here must be called under the lock.

    //  Change the state, log it and tell the listeners.
    void set_state(ProgramState state);
    //  Same as the `report_...()` functions above, for when you hold the lock.
    void push_stats();
    void push_error(const std::string& message);
    void push_download_error(const std::string& message);
    //  Read the stats file and add up the stats of the program's past runs.
    void load_historical_stats();
    //  Must NOT be called under the lock: it does file I/O and would block
    //  the UI thread waiting on m_lock. Takes a snapshot string instead of
    //  touching m_current_stats.
    void save_stats_to_file(std::string stats_snapshot);


private:
    //  Exists while the program's code runs. It owns the scope that cancels the
    //  program, and points `m_scope` to it.
    class RunningProgramScope{
    public:
        RunningProgramScope(ProgramSession& session);
        ~RunningProgramScope();

    private:
        ProgramSession& m_session;
        CancellableHolder<CancellableScope> m_scope;
    };

    //  Wait until the program's code has ended. Return at once if it isn't running.
    void wait_for_finish(){
        std::unique_lock<Mutex> lg(m_lock);
        m_cv.wait(lg, [this]{ return m_scope == nullptr; });
    }

    //  Called in a dedicated program thread to run the automation program.
    //  `start_program()` sets the state to RUNNING, then dispatches this function on the program thread.
    //  The function performs following steps:
    //    1. Check the settings and load the stats.
    //    2. Download the resources that the program needs.
    //    3. Run the program and find out how it ended. Report any error.
    //    4. Save the stats.
    //    5. Set the state to STOPPED, and tell the listeners how the run ended.
    //  If step 1 or 2 fails, or the user stops the program before step 1 or during
    //  a download, skip to step 5.
    void run_program();


private:
    //  Resources that the program needs

    //  Throw `InternalProgramError` if the program asks for a resource that the app
    //  doesn't know.
    void validate_resource_list();

    //  Find which of the program's resources are not downloaded yet.
    //    - return struct that contains the list of missing resources and boolean upgrade_warning.
    //    - upgrade_warning: is true if we need to warn the user to upgrade CC.
    //      i.e. the resource that was/will be downloaded is more updated than what the program is expecting
    //    - a resource is considered to be missing if its ResourceVersionStatus is OUTDATED or NOT_APPLICABLE.
    //    - throw OperationFailedException if one of the required_resources isn't found within remote_resource_download_list
    RequiredResourceResult find_missing_resources();

    //  Download the program's missing resources and wait until they are done.
    //  Return true if the program now has everything it needs. Return false if a
    //  download failed or "scope" was cancelled, e.g. because the user stopped
    //  the program. This shows the errors to the user and doesn't throw them.
    bool download_prereqs(CancellableScope& scope);

    void report_download_added(std::shared_ptr<ResourceDownload> download_ptr);
    void report_all_downloads_done();


private:
    const ProgramDescriptor& m_descriptor;

    TaggedLogger m_logger;


    mutable Mutex m_lock;
    //  Notified when the program's code has ended, see `wait_for_finish()`, and when
    //  a listener is removed, see `~ProgramSession()`.
    ConditionVariable m_cv;

    std::atomic<WallClock> m_last_state_change;
    std::atomic<ProgramState> m_state;
    //  See `state_and_last_outcome()`. Guarded by `m_lock`.
    LastProgramOutcome m_last_program_outcome;

    // ProgramMissingResourceTracker m_missing_resource_tracker;

    //  The thread that runs `run_program()`.
    AsyncTask m_program_thread;

    //  Null if the program doesn't keep stats.
    std::unique_ptr<StatsTracker> m_historical_stats;
    //  Also null before the first run.
    std::unique_ptr<StatsTracker> m_current_stats;

    ListenerSet<Listener> m_listeners;


protected:
    //  The program itself: its options and its code. Child classes set this in
    //  their constructor.
    std::unique_ptr<ProgramInstance> m_instance;

    //  Cancel this to stop the program. Null when the program's code isn't running.
    //  Guarded by `m_lock`.
    CancellableScope* m_scope;
};



}
#endif
