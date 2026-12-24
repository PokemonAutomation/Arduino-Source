/*  Console System Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  This class holds the run-time state of an entire Switch system.
 *
 *    - Camera
 *    - Audio
 *    - Video Overlay
 *    - Controllers
 *
 *  This class is fully thread-safe. You can call any functions from anywhere at
 *  anytime.
 *
 *  Warning: Constructing this class requires an "option" parameter. It is not
 *  safe to modify this "option" parameter during the lifetime of this class.
 *
 */

#ifndef PokemonAutomation_GameConsole_ConsoleSystemSession_H
#define PokemonAutomation_GameConsole_ConsoleSystemSession_H

#include "Common/Cpp/UiWrapper.h"
#include "Common/Cpp/EarlyShutdown.h"
#include "Common/Cpp/Logging/TaggedLogger.h"
#include "Common/Cpp/Containers/FixedLimitVector.h"
#include "CommonFramework/AudioPipeline/AudioSession.h"
#include "CommonFramework/VideoPipeline/VideoSession.h"
#include "CommonFramework/VideoPipeline/VideoOverlaySession.h"
#include "CommonFramework/Recording/StreamHistorySession.h"
#include "ControllerInput/ControllerInput.h"
#include "Controllers/ControllerSession.h"
#include "Integrations/ProgramTrackerInterfaces.h"
#include "ConsoleSystemOption.h"

namespace PokemonAutomation{
    class MemoryUtilizationStats;
    class CpuUtilizationStat;
    class ThreadUtilizationStat;
namespace GameConsole{


class ConsoleSystemSession final
    : public UiState<ConsoleSystemSession>
    , public TryShutdownable
    , public TrackableConsole
    , private VideoDisplayHidListener
    , private ControllerInputListener
{
public:
    struct Listener{
        virtual void on_input_status_change(const std::string& status){}
        virtual void on_lock_controllers(){}
        virtual void on_unlock_controllers(){}
    };

    void add_listener(Listener& listener){
        m_listeners.add(listener);
    }
    void remove_listener(Listener& listener){
        m_listeners.remove(listener);
    }


public:
    virtual bool try_shutdown() noexcept override;
    ~ConsoleSystemSession();

    // Constructor that takes ownership of the option
    ConsoleSystemSession(
        std::unique_ptr<ConsoleSystemOption> option,
        bool allow_commands_while_locked,
        size_t console_number,
        uint64_t panel_tracking_id,
        std::unique_ptr<ConfigOption> extra_option
    );
    
    // Constructor that borrows the option (kept for backward compatibility)
    ConsoleSystemSession(
        ConsoleSystemOption& option,
        bool allow_commands_while_locked,
        size_t console_number,
        uint64_t panel_tracking_id,
        std::unique_ptr<ConfigOption> extra_option
    );


public:
    size_t console_number() const{ return m_console_number; }
    bool allow_commands_while_locked() const{ return m_allow_commands_while_locked; }
    std::string status() const;

    Logger& logger(){ return m_logger; }

    VideoSession& video(){ return m_video; }
    AudioSession& audio(){ return m_audio; }
    VideoOverlaySession& overlay(){ return m_overlay; }
    const StreamHistorySession& stream_history() const{ return m_history; }
    ConfigOption* extra_option(){ return m_extra_option.get(); }


public:
    virtual VideoFeed& video_feed() noexcept override{ return video(); }
    virtual AudioFeed& audio_feed() noexcept override{ return audio(); }
    virtual size_t controllers() const noexcept override{ return m_controllers.size(); }
    virtual ControllerSession& controller(size_t index) noexcept override{ return m_controllers[index].session; }

    JsonValue to_json() const;
    void load_json(const JsonValue& json);


public:
    void lock_controllers(std::string reason);
    void unlock_controllers();
    void save_history(const std::string& filename);


private:
    std::string update_status();

    virtual void on_focus_in() override;
    virtual void on_focus_out() override;

    virtual void run_controller_input(ControllerInputState& state) override;


private:
    const bool m_allow_commands_while_locked;

    //  The console # within a program.
    const size_t m_console_number;
    uint64_t m_console_tracking_id = 0;

    TaggedLogger m_logger;
    std::unique_ptr<ConsoleSystemOption> m_option_storage;  // Owned option (null if borrowed)
    ConsoleSystemOption& m_option;
    std::unique_ptr<ConfigOption> m_extra_option;

    VideoSession m_video;
    AudioSession m_audio;
    VideoOverlaySession m_overlay;

    struct ControllerEntry{
        TaggedLogger logger;
        ControllerSession session;

        ControllerEntry(TaggedLogger& p_logger, ControllerOption& option)
            : logger(p_logger)
            , session(logger, option, std::nullopt)
        {}
        ControllerEntry(TaggedLogger& p_logger, size_t p_controller_index, ControllerOption& option)
            : logger(p_logger, std::to_string(p_controller_index))
            , session(logger, option, p_controller_index)
        {}
    };
    FixedLimitVector<ControllerEntry> m_controllers;

    StreamHistorySession m_history;

    mutable Mutex m_lock;
    std::string m_lock_controllers_reason;
    bool m_focused = false;
    std::string m_status_text;

    std::unique_ptr<MemoryUtilizationStats> m_memory_usage;
    std::unique_ptr<CpuUtilizationStat> m_cpu_utilization;
    std::unique_ptr<ThreadUtilizationStat> m_main_thread_utilization;

    ListenerSet<Listener> m_listeners;
};





}
}
#endif
