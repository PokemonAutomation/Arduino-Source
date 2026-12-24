/*  Multi-Console System Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/EarlyShutdown.h"
#include "Common/Cpp/Containers/FixedLimitVector.tpp"
#include "Common/Cpp/Json/JsonObject.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "CommonFramework/Logging/Logger.h"
#include "MultiConsoleSystemSession.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace GameConsole{


void MultiConsoleSystemSession::add_listener(Listener& listener){
    m_listeners.add(listener);
}
void MultiConsoleSystemSession::remove_listener(Listener& listener){
    m_listeners.remove(listener);
}

bool MultiConsoleSystemSession::try_shutdown() noexcept{
    bool success = true;
    for (std::unique_ptr<ConsoleSystemSession>& console : m_consoles){
        success &= console->try_shutdown();
    }
    return success;
}
MultiConsoleSystemSession::~MultiConsoleSystemSession(){
    blocking_shutdown(
        m_logger,
        "MultiConsoleSystemSession",
        [this]{ return MultiConsoleSystemSession::try_shutdown(); }
    );
}

MultiConsoleSystemSession::MultiConsoleSystemSession(
    size_t min_consoles,
    size_t max_consoles,
    size_t consoles,
    bool allow_commands_while_locked,
    uint64_t panel_tracking_id,
    OptionFactory option_factory,
    ExtraOptionFactory extra_option_factory
)
    : m_logger(global_logger_tagged())
    , m_option(
        min_consoles,
        max_consoles,
        consoles,
        option_factory
    )
    , m_allow_commands_while_locked(allow_commands_while_locked)
    , m_panel_tracking_id(panel_tracking_id)
    , m_extra_option_factory(std::move(extra_option_factory))
    , m_consoles(m_option.active_consoles())
{
    size_t count = m_option.active_consoles();
    for (size_t c = 0; c < count; c++){
        m_consoles.emplace_back(
            std::make_unique<ConsoleSystemSession>(
                m_option[c],
                allow_commands_while_locked,
                c,
                panel_tracking_id,
                m_extra_option_factory ? m_extra_option_factory(c) : nullptr
            )
        );
    }
}

void MultiConsoleSystemSession::lock_controllers(const std::string& reason){
    std::unique_lock<Mutex> lg1(m_state_lock);
    m_listeners.run_method(&Listener::on_console_count_lock, true);
    for (std::unique_ptr<ConsoleSystemSession>& console : m_consoles){
        console->lock_controllers(reason);
    }
}
void MultiConsoleSystemSession::unlock_controllers(){
    std::unique_lock<Mutex> lg1(m_state_lock);
    for (std::unique_ptr<ConsoleSystemSession>& console : m_consoles){
        console->unlock_controllers();
    }
    m_listeners.run_method(&Listener::on_console_count_lock, false);
}


void MultiConsoleSystemSession::add_console_count_lock(Listener& listener){
//    cout << "add_console_count_lock()" << endl;
    std::lock_guard<Mutex> lg(m_state_lock);
    m_count_locks.insert(&listener);
}
void MultiConsoleSystemSession::remove_console_count_lock(Listener& listener){
//    cout << "remove_console_count_lock()" << endl;
    std::lock_guard<Mutex> lg(m_state_lock);
    m_count_locks.erase(&listener);
}

void MultiConsoleSystemSession::set_active_consoles(size_t count, bool sync_to_cache){
#if 0
    //  Can't skip this or first time JSON loading fails.
    {
        std::lock_guard<Mutex> lg(m_state_lock);
        if (count == m_option.active_consoles() &&
            count == m_consoles.size()
        ){
            return;
        }
    }
#endif

    std::lock_guard<Mutex> lg0(m_resize_lock);

    //  Signal all listeners to drop locks.
    m_listeners.run_method(&Listener::shutdown);

    {
        std::unique_lock<Mutex> lg1(m_state_lock);

        //  Wait for all locks to be dropped.
        m_cv.wait(lg1, [this]{
            return m_count_locks.empty();
        });

        //  Sync extra options to the cache before destroying sessions.
        if (sync_to_cache){
            for (size_t c = 0; c < m_consoles.size(); c++){
                m_option[c].m_extra_option_config = m_consoles[c]->extra_option_to_json();
            }
        }
        m_consoles.reset(count);
        m_option.resize(count);
        for (size_t c = 0; c < count; c++){
            m_consoles.emplace_back(
                std::make_unique<ConsoleSystemSession>(
                    m_option[c],
                    m_allow_commands_while_locked,
                    c,
                    m_panel_tracking_id,
                    m_extra_option_factory ? m_extra_option_factory(c) : nullptr
                )
            );
        }
        //  Load extra options from the cache into the new sessions.
        for (size_t c = 0; c < count; c++){
            m_consoles[c]->load_extra_option(m_option[c].m_extra_option_config);
        }
    }

    //  Signal all listeners it's ok to re-lock.
    m_listeners.run_method(&Listener::startup, count);
}


JsonValue MultiConsoleSystemSession::to_json() const{
    std::lock_guard<Mutex> lg(m_state_lock);
    JsonObject obj;
    obj["ActiveDevices"] = m_option.active_consoles();
    {
        JsonArray array;
        for (size_t c = 0; c < m_option.max_consoles(); c++){
            if (c < m_consoles.size()){
                //  Active console: use the session (source of truth for extra option).
                array.push_back(m_consoles[c].get()->to_json());
            } else {
                //  Inactive console: use the cached ConsoleSystemOption.
                array.push_back(m_option[c].to_json());
            }
        }
        obj["DeviceList"] = std::move(array);
    }
    return obj;
}
void MultiConsoleSystemSession::load_json(const JsonValue& json){
    {
        std::lock_guard<Mutex> lg(m_state_lock);
        m_option.load_json(json);
    }
//    cout << "MultiConsoleSystemSession::load_json(): " << m_option.active_consoles() << endl;
    set_active_consoles(m_option.active_consoles(), false);
}




}
}
