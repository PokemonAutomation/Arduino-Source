/*  Program Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <future>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PanicDump.h"
#include "Common/Cpp/ScopeExit.h"
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/Exceptions/FatalProgramException.h"
#include "CommonFramework/Exceptions/ProgramFinishedException.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/Options/Environment/SleepSuppressOption.h"
#include "CommonFramework/ProgramSession.h"
#include "CommonFramework/ProgramStats/StatsDatabase.h"
#include "CommonFramework/Notifications/ProgramInfo.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/Panels/ProgramDescriptor.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "CommonFramework/ResourceDownload/ProgramMissingResourceTracker.h"
#include "CommonFramework/ResourceDownload/GlobalResourceDownloadManager.h"
#include "CommonFramework/ResourceDownload/ResourceDownloadHelpers.h"

namespace PokemonAutomation{



ProgramSession::RunningProgramScope::RunningProgramScope(ProgramSession& session)
    : m_session(session)
{
    std::lock_guard<Mutex> lg(session.m_lock);
    if (session.m_scope != nullptr){
        throw InternalProgramError(
            &session.m_logger,
            PA_CURRENT_FUNCTION,
            "Program is already running."
        );
    }
    session.m_scope = &m_scope;

    //  If someone stopped the program while there was no scope to cancel yet,
    //  cancel it now.
    if (session.current_state() == ProgramState::STOPPING){
        m_scope.cancel(std::make_exception_ptr(ProgramCancelledException()));
    }
}
ProgramSession::RunningProgramScope::~RunningProgramScope(){
    {
        std::lock_guard<Mutex> lg(m_session.m_lock);
        m_session.m_scope = nullptr;
    }
    m_session.m_cv.notify_all();
}





void ProgramSession::add_listener(Listener& listener){
    m_listeners.add(listener);
}
void ProgramSession::remove_listener(Listener& listener){
    //  Hold the lock until the end, so that `~ProgramSession()` can't destroy this
    //  object while this function still uses it.
    std::lock_guard<Mutex> lg(m_lock);
    m_listeners.remove(listener);
    m_cv.notify_all();
}



ProgramSession::ProgramSession(const ProgramDescriptor& descriptor)
    : m_descriptor(descriptor)
    , m_logger(global_logger_raw(), "Program")
    , m_last_state_change(current_time())
    , m_state(ProgramState::STOPPED)
    , m_scope(nullptr)
{
    load_historical_stats();
    try{
        validate_resource_list();
    }catch (FileException& e){
        e.log(global_logger_tagged());
    }
}
ProgramSession::~ProgramSession(){
//    ProgramSession::request_program_stop();
//    join_program_thread();

    //  The program has ended, so every thread that waited for its outcome is awake.
    //  Wait until those threads have removed their listeners.
    std::unique_lock<Mutex> lg(m_lock);
    m_cv.wait(lg, [this]{ return m_listeners.empty(); });
}

void ProgramSession::join_program_thread() noexcept{
    m_program_thread.wait_and_ignore_exceptions();
}



const std::string& ProgramSession::identifier() const{
    return m_descriptor.identifier();
}
std::string ProgramSession::current_stats() const{
    std::lock_guard<Mutex> lg(m_lock);
    if (m_current_stats){
        return m_current_stats->to_str(StatsTracker::DISPLAY_ON_SCREEN);
    }
    return "";
}
std::string ProgramSession::historical_stats() const{
    std::lock_guard<Mutex> lg(m_lock);
    if (m_historical_stats){
        return m_historical_stats->to_str(StatsTracker::DISPLAY_ON_SCREEN);
    }
    return "";
}
WallClock ProgramSession::last_state_change() const{
    return m_last_state_change.load(std::memory_order_relaxed);
}
ProgramState ProgramSession::state_and_last_outcome(LastProgramOutcome& last_outcome) const{
    std::lock_guard<Mutex> lg(m_lock);
    last_outcome = m_last_program_outcome;
    return current_state();
}

void ProgramSession::cancel_and_wait_for_finish(){
    {
        std::lock_guard<Mutex> lg(m_lock);
        //  If the program is still starting, there is no scope to cancel yet.
        //  set state to STOPPING to tell the `RunningProgramScope` to cancel.
        if (current_state() == ProgramState::RUNNING){
            set_state(ProgramState::STOPPING);
        }
        if (m_scope != nullptr){
            m_scope->cancel(std::make_exception_ptr(ProgramCancelledException()));
        }
    }
    wait_for_finish();
}


void ProgramSession::report_stats_changed(){
    std::lock_guard<Mutex> lg(m_lock);
    push_stats();
}
void ProgramSession::report_error(const std::string& message){
    std::lock_guard<Mutex> lg(m_lock);
    push_error(message);
}


void ProgramSession::validate_resource_list(){
    const std::unordered_set<std::string>& master_list = all_resource_names();
    for (const std::string& resource_string : m_descriptor.required_resources()){
        if (!master_list.contains(resource_string)){
            throw InternalProgramError(
                nullptr,
                PA_CURRENT_FUNCTION,
                "validate_resource_list(): Invalid resource in descriptor."
            );
        }
    }
}
void ProgramSession::report_download_error(const std::string& message){
    std::lock_guard<Mutex> lg(m_lock);
    push_download_error(message);
}
void ProgramSession::report_download_added(std::shared_ptr<ResourceDownload> download_ptr){
    // std::lock_guard<Mutex> lg(m_lock);
    m_listeners.run_method(&Listener::download_added, std::move(download_ptr));
}
void ProgramSession::report_all_downloads_done(){
    m_listeners.run_method(&Listener::all_downloads_done);
}


void ProgramSession::set_state(ProgramState state){
    switch (state){
    case ProgramState::NOT_READY:
        m_logger.info("Program State: NOT_READY");
        break;
    case ProgramState::STOPPED:
        m_logger.info("Program State: STOPPED");
        break;
    case ProgramState::RUNNING:
        m_logger.info("Program State: RUNNING");
        break;
    case ProgramState::STOPPING:
        m_logger.info("Program State: STOPPING");
        break;
    }
    m_state.store(state, std::memory_order_relaxed);
    m_listeners.run_method(&Listener::state_change, state);
}
void ProgramSession::push_stats(){
    m_listeners.run_method(
        &Listener::stats_update,
        m_current_stats.get(),
        m_historical_stats.get()
    );
}
void ProgramSession::push_error(const std::string& message){
    m_listeners.run_method(&Listener::error, message);
}

void ProgramSession::push_download_error(const std::string& message){
    m_listeners.run_method(&Listener::download_error, message);
}


void ProgramSession::load_historical_stats(){
    //  Load historical stats.
    std::unique_ptr<StatsTracker> stats = m_descriptor.make_stats();
    if (stats){
        m_logger.log("Loading historical stats...");
//        m_current_stats = m_descriptor.make_stats();
        StatSet set;
        set.open_from_file(GlobalSettings::instance().STATS_FILE);
        const std::string& identifier = m_descriptor.identifier();
        StatList& list = set[identifier];
        if (list.size() != 0){
            list.aggregate(*stats);
        }
        m_historical_stats = std::move(stats);
    }
}
void ProgramSession::save_stats_to_file(std::string stats_snapshot){
    if (stats_snapshot.empty()){
        return;
    }

    m_logger.log("Saving historical stats...");
    bool ok = StatSet::update_file(
        GlobalSettings::instance().STATS_FILE,
        m_descriptor.identifier(),
        stats_snapshot
    );
    if (ok){
        m_logger.log("Stats successfully saved!", COLOR_BLUE);
    }else{
        m_logger.log("Unable to save stats.", COLOR_RED);
        push_error("Unable to save stats.");
    }
}


std::string ProgramSession::start_program(){
    m_logger.log("Received Program Start Request");
    std::lock_guard<Mutex> lg(m_lock);

    ProgramState state = this->current_state();
    switch (state){
    case ProgramState::NOT_READY:
        m_logger.log("Program is not ready.", COLOR_RED);
        return "Program is not ready.";

    case ProgramState::STOPPED:{
        std::string error = check_validity();
        if (!error.empty()){
            m_logger.log(error, COLOR_RED);
            return error;
        }

        //  Wait for previous program thread to finish.
        join_program_thread();

        //  Now start the program.
        m_logger.log("Starting program...");
        m_last_state_change.store(current_time(), std::memory_order_relaxed);
        m_last_program_outcome = LastProgramOutcome{};
        set_state(ProgramState::RUNNING);
        m_program_thread = GlobalThreadPools::unlimited_realtime().dispatch_now_blocking(
            [this]{
                run_with_catch(
                    "ProgramSession::start_program()",
                    [this]{ run_program(); }
                );
            }
        );
#if 0
        m_thread = Thread([this]{
            run_with_catch(
                "ProgramSession::start_program()",
                [this]{ run_program(); }
            );
        });
#endif
        return "";
    }
    case ProgramState::RUNNING:
        m_logger.log("Program is already running.", COLOR_RED);
        return "Program is already running.";

    case ProgramState::STOPPING:
        m_logger.log("Program is currently stopping.", COLOR_RED);
        return "Program is currently stopping.";
    }

    throw InternalProgramError(
        &m_logger,
        PA_CURRENT_FUNCTION,
        "Invalid State: " + std::to_string((int)state)
    );
}
std::string ProgramSession::stop_program(){
    m_logger.log("Received Stop Request");
    {
        std::lock_guard<Mutex> lg(m_lock);

        ProgramState state = this->current_state();
        switch (state){
        case ProgramState::NOT_READY:
            m_logger.log("Program is not ready.", COLOR_RED);
            return "Program is not ready.";
        case ProgramState::STOPPED:
            m_logger.log("Program is already stopped.", COLOR_RED);
            return "Program is already stopped.";
        case ProgramState::RUNNING:
            m_logger.log("Stopping program...");
            set_state(ProgramState::STOPPING);
            if (m_scope != nullptr){
                m_scope->cancel(std::make_exception_ptr(ProgramCancelledException()));
            }
            break;
        case ProgramState::STOPPING:
            m_logger.log("Program is already stopping.", COLOR_RED);
            return "Program is already stopping.";
        default:
            throw InternalProgramError(
                &m_logger,
                PA_CURRENT_FUNCTION,
                "Invalid State: " + std::to_string((int)state)
            );
        }
    }
    wait_for_finish();
    m_last_state_change.store(current_time(), std::memory_order_relaxed);
    return "";
}



void ProgramSession::run_program(){
    //  Keep the computer awake during the run, if the user's settings say so.
    SleepSuppressScope sleep_scope(GlobalSettings::instance().SLEEP_SUPPRESS->PROGRAM_RUNNING);

    //  How this run ended. Every expected way out of this function changes it.
    LastProgramOutcome program_outcome{ProgramOutcomeType::FAILED, "Unknown error."};

    //  However this function ends, set the state to STOPPED and report the outcome.
    //  Otherwise the program can't be started again.
    //  This must be the last thing that takes the lock: once the state is STOPPED,
    //  `start_program()` can hold the lock while it waits for this thread to end.
    //  It also comes after the stats are on disk, so an immediate restart cannot
    //  load historical stats before the save finishes.
    //  Take the lock, because `start_program()` and `stop_program()` check the
    //  state and then act on it under the lock.
    ScopeExit end_run([&]{
        std::lock_guard<Mutex> lg(m_lock);
        m_last_program_outcome = program_outcome;
        //  Set the state first, so a thread that a listener wakes sees the program
        //  as stopped.
        set_state(ProgramState::STOPPED);
        m_listeners.run_method(&Listener::outcome_determined, program_outcome);
    });

    {
        std::lock_guard<Mutex> lg(m_lock);
        if (current_state() != ProgramState::RUNNING){
            //  Someone stopped the program before this thread started.
            program_outcome = {ProgramOutcomeType::STOPPED, ""};
            return;
        }

        //  Check the settings again, in case they changed after `start_program()`
        //  checked them.
        std::string error = check_validity();
        if (!error.empty()){
            m_logger.log(error, COLOR_RED);
            push_error(error);
            program_outcome = {ProgramOutcomeType::FAILED, std::move(error)};
            return;
        }

        //  Start this run's stats from zero, load the totals of the past runs, and
        //  show both in the UI.
        m_current_stats = m_descriptor.make_stats();
        load_historical_stats();
        push_stats();
    }

    //  Clear what the options remember from the last run. This keeps the user's
    //  settings.
    m_instance->options().reset_state();

    //  Notifications and error reports use this to say which program they are about.
    ProgramInfo program_info(
        identifier(),
        m_descriptor.category(),
        m_descriptor.display_name(),
        last_state_change()
    );

    {
        //  While this exists, `m_scope` is set, so `stop_program()` can cancel the run.
        RunningProgramScope running_scope(*this);
        //  Download the missing resources. This returns false if a download failed, in
        //  which case the user has already been told why, or if the user stopped the
        //  program.
        if (!download_prereqs(*m_scope)){
            if (current_state() == ProgramState::STOPPING){
                program_outcome = {ProgramOutcomeType::STOPPED, ""};
            }else{
                program_outcome = {ProgramOutcomeType::FAILED, "Could not download the resources that the program needs."};
            }
            return;
        }
        //  What the program works with, e.g. its consoles and stats.
        std::unique_ptr<ProgramEnvironment> env;
        try{
            env = make_env(program_info);
        }catch (ProgramCancelledException&){
            //  The user stopped the program before it was ready to run.
            program_outcome = {ProgramOutcomeType::STOPPED, ""};
            return;
        }
        try{
            logger().log("<b>Starting Program: " + identifier() + "</b>");
            env->log_to_ui("- Starting Program -");
            //  E.g. throw if the program needs video and there is none.
            m_instance->run_start_program_checks(m_descriptor, *env);
            //  Run the program's own code. It returns if the program reaches its end.
            //  If the program ends in any other way, it throws, and a catch below
            //  turns that into the outcome.
            internal_run_program(*env);
            //  Some programs return instead of throwing when the user stops them, e.g.
            //  the Unit Test Runner. This throws if the program was stopped.
            m_scope->throw_if_cancelled();
            env->log_to_ui("- Program Finished -");
            logger().log("Program finished normally!", COLOR_BLUE);
            program_outcome = {ProgramOutcomeType::FINISHED, ""};
        }catch (OperationCancelledException&){
            //  Something inside the program was cancelled. Treat it like a stop.
            env->log_to_ui("- Program Stopped -");
            program_outcome = {ProgramOutcomeType::STOPPED, ""};
        }catch (ProgramCancelledException&){
            //  The user stopped the program.
            env->log_to_ui("- Program Stopped -");
            program_outcome = {ProgramOutcomeType::STOPPED, ""};
        }catch (ProgramFinishedException& e){
            //  The program decided that it is done. This is not an error.
            logger().log("Program finished early!", COLOR_BLUE);
            env->log_to_ui("- Program Finished -");
            program_outcome = {ProgramOutcomeType::FINISHED, e.message()};
            send_program_finished_notification(
                *env, m_instance->NOTIFICATION_PROGRAM_FINISH,
                e.message(),
                e.screenshot_view()
            );
        }catch (InvalidConnectionStateException& e){
            //  The controller connection was not ready for a command.
            logger().log("Program stopped due to connection issue.", COLOR_RED);
            env->log_to_ui("- Invalid Connection -", COLOR_RED);
            std::string message = e.message();
            if (message.empty()){
                message = e.name();
            }
            report_error(message);
            program_outcome = {ProgramOutcomeType::FAILED, message};
        }catch (FatalProgramException& e){
            //  An error that the program can't recover from.
            logger().log("Program stopped with an exception!", COLOR_RED);
            env->log_to_ui("- Program Error -", COLOR_RED);

            std::string message = e.message();
            if (message.empty()){
                message = e.name();
            }
            report_error(message);
            program_outcome = {ProgramOutcomeType::FAILED, message};
            e.send_fatal_error_notif_and_telemetry_report(*env, m_instance->NOTIFICATION_ERROR_FATAL);
        }catch (OperationFailedExceptionWithScreenshot& e){
            //  Something failed in the game. The report includes a screenshot.
            //  This must come before its base class `OperationFailedException`.
            logger().log("Program stopped with an exception!", COLOR_RED);
            env->log_to_ui("- Program Error -", COLOR_RED);

            std::string message = e.message();
            if (message.empty()){
                message = e.name();
            }
            report_error(message);
            program_outcome = {ProgramOutcomeType::FAILED, message};
            e.send_fatal_error_notif_and_telemetry_report(*env, m_instance->NOTIFICATION_ERROR_FATAL);
        }catch (OperationFailedException& e){ //  no screenshot
            logger().log("Program stopped with an exception!", COLOR_RED);
            env->log_to_ui("- Program Error -", COLOR_RED);

            std::string message = e.message();
            if (message.empty()){
                message = e.name();
            }
            report_error(message);
            program_outcome = {ProgramOutcomeType::FAILED, message};
            e.send_fatal_error_notif_and_telemetry_report(*env, m_instance->NOTIFICATION_ERROR_FATAL);
        }catch (Exception& e){
            //  Any other error type of ours, e.g. a file error.
            logger().log("Program stopped with an exception!", COLOR_RED);
            env->log_to_ui("- Program Error -", COLOR_RED);
            std::string message = e.message();
            if (message.empty()){
                message = e.name();
            }
            report_error(message);
            program_outcome = {ProgramOutcomeType::FAILED, message};
            send_program_fatal_error_notification(
                *env, m_instance->NOTIFICATION_ERROR_FATAL,
                message
            );
        }catch (std::exception& e){
            //  An error from the C++ standard library or another library.
            logger().log("Program stopped with an exception!", COLOR_RED);
            env->log_to_ui("- Program Error -", COLOR_RED);
            std::string message = e.what();
            if (message.empty()){
                message = "Unknown std::exception.";
            }
            report_error(message);
            program_outcome = {ProgramOutcomeType::FAILED, message};
            send_program_fatal_error_notification(
                *env, m_instance->NOTIFICATION_ERROR_FATAL,
                message
            );
        }catch (...){
            //  Something was thrown that is not an exception class.
            logger().log("Program stopped with an exception!", COLOR_RED);
            env->log_to_ui("- Unknown Error -", COLOR_RED);
            report_error("Unknown error.");
            program_outcome = {ProgramOutcomeType::FAILED, "Unknown error."};
            send_program_fatal_error_notification(
                *env, m_instance->NOTIFICATION_ERROR_FATAL,
                "Unknown error."
            );
        }
    }

    std::string stats_snapshot;
    {
        std::lock_guard<Mutex> lg(m_lock);

        //  Snapshot the stats while the tracker pointers are guaranteed valid.
        //  Only the serialization happens under the lock; the file I/O below
        //  must not run under it, or the UI thread waiting in
        //  wait_for_finish() would block on m_lock for the duration of the
        //  write, freezing the UI.
        if (m_current_stats){
            stats_snapshot = m_current_stats->to_str(StatsTracker::SAVE_TO_STATS_FILE);
        }

        push_stats();
    }

    save_stats_to_file(std::move(stats_snapshot));
}



RequiredResourceResult ProgramSession::find_missing_resources(){

    bool upgrade_warning = false;

    std::vector<std::string> missing_resources;
    for(const std::string& resource_type : m_descriptor.required_resources()){
        ResourceVersionStatus version_status = get_local_version_info(resource_type).version_status;

        switch(version_status){
        case ResourceVersionStatus::CURRENT:
            //  we have this resource, check the next one
            continue;
        case ResourceVersionStatus::FUTURE_VERSION:
            //  we have this resource, check the next one
            //  however, the resource that was downloaded is more updated than what the program is expecting
            //  warn the user to upgrade CC.
            upgrade_warning = true;
            continue;
        case ResourceVersionStatus::OUTDATED:
        case ResourceVersionStatus::NOT_APPLICABLE:{
            //  we don't have the resource. check remote to see if correct version is available.
            DownloadedResourceMetadata remote_resource = get_remote_resource_metadata_from_resource_slug(resource_type);
            DownloadedResourceMetadata expected_resource = get_expected_resource_metadata_from_resource_slug(resource_type);
            uint16_t expected_version_num = expected_resource.version_num.value();
            uint16_t remote_version_num = remote_resource.version_num.value();

            if (expected_version_num < remote_version_num){
                //  remote version is more updated than we expect
                //  warn the user to upgrade CC.
                upgrade_warning = true;

            }else if (expected_version_num > remote_version_num){
                throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "resources_to_download: expected_version_num > remote_version_num. This shouldn't happen."); 
            }

            missing_resources.emplace_back(remote_resource.resource_name);

            break;
        }
        default:
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "resources_to_download: Unknown enum."); 
        }
    }


    return RequiredResourceResult{std::move(missing_resources), upgrade_warning};

}



bool ProgramSession::download_prereqs(CancellableScope& scope){
    try{
        auto [missing_resources, requires_upgrade] = find_missing_resources();

        if (requires_upgrade){ 
            std::string warning_string = 
                "The program is expecting an older version of a resource than is available. "
                "This likely means that your version of Computer Control is out of date. "
                "We recommend that you upgrade the Computer Control program.";
            report_error(warning_string);
            // cout << warning_string << endl;
        }
        if (missing_resources.empty()){
            // cout << "required_download_list is empty. Start the program." << endl;

            return true;
        }

        //  1. Create a C++ standard promise to hold the final boolean result
        std::promise<bool> download_promise;
        std::future<bool> download_future = download_promise.get_future();

        //  ProgramMissingResourceTracker is responsible for calling report_error() if
        //  the download fails, or if exceptions are thrown within the download.
        ProgramMissingResourceTracker missing_resource_tracker(scope, download_promise, *this);

        if (scope.cancelled()){
            return false;
        }

        GlobalResourceDownloadManager& global_download_manager = GlobalResourceDownloadManager::instance();
        for (const std::string& resource_slug : missing_resources){
            // cout << download_ptr->get_name() << endl;

            auto download_ptr = global_download_manager.add_to_download_list(resource_slug);
            if (!download_ptr){
                std::cerr << "Error: Null download pointer for " << resource_slug << std::endl;
                continue;
            }
            missing_resource_tracker.add_resource(download_ptr);
            report_download_added(download_ptr);
        }
        missing_resource_tracker.finalize_initial_batch();

        //  Block until the ProgramMissingResourceTracker calls set_value(), 
        //  when the downloads all succeed, or one fails, or the user clicks "Stop Program"
        bool success = download_future.get();

        report_all_downloads_done();

        return success;
    }catch(OperationFailedException& e){
        report_error(e.message());
    }catch(InternalProgramError& e){
        report_error(e.message());
    }catch (const std::exception& e){
        std::string message = std::string(e.what()) + "Report this as an error.";
        report_error(message);
    }catch(...){
        report_error("show_download_prereqs_popup: Unknown exception caught. Report this as an error.");
    }

    return false;

}








}
