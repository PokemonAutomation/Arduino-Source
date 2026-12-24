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
    ExtraOptionFactory extra_option_factory
)
    : m_logger(global_logger_tagged())
    , m_option(
        min_consoles,
        max_consoles,
        consoles
    )
    , m_allow_commands_while_locked(allow_commands_while_locked)
    , m_panel_tracking_id(panel_tracking_id)
    , m_extra_option_factory(std::move(extra_option_factory))
    , m_consoles(m_option.active_consoles())
{
    size_t count = m_option.active_consoles();
    for (size_t c = 0; c < count; c++){
        //  Create ConsoleSystemOption and pass ownership to ConsoleSystemSession
        auto option = std::make_unique<ConsoleSystemOption>(1);
        m_consoles.emplace_back(
            std::make_unique<ConsoleSystemSession>(
                std::move(option),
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

void MultiConsoleSystemSession::set_active_consoles(size_t count){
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

        size_t old_count = m_consoles.size();
        
        //  Sync JSON cache for sessions being destroyed
        if (count < old_count){
            for (size_t c = count; c < old_count; c++){
                m_option.get_json(c) = m_consoles[c]->to_json();
            }
        }
        
        m_consoles.reset(count);
        m_option.resize(count);
        
        //  Create new sessions, loading from JSON cache
        for (size_t c = 0; c < count; c++){
            auto option = std::make_unique<ConsoleSystemOption>(1);
            auto session = std::make_unique<ConsoleSystemSession>(
                std::move(option),
                m_allow_commands_while_locked,
                c,
                m_panel_tracking_id,
                m_extra_option_factory ? m_extra_option_factory(c) : nullptr
            );
            
            //  Load state from JSON cache
            session->load_json(m_option.get_json(c));
            
            m_consoles.emplace_back(std::move(session));
        }
    }

    //  Signal all listeners it's ok to re-lock.
    m_listeners.run_method(&Listener::startup, count);
}


JsonValue MultiConsoleSystemSession::to_json() const{
    std::lock_guard<Mutex> lg(m_state_lock);
    
    //  Build JSON with active sessions serialized on-the-fly
    //  and inactive sessions from the cache
    JsonObject obj;
    obj["ActiveDevices"] = m_option.active_consoles();
    {
        JsonArray array;
        for (size_t c = 0; c < m_option.max_consoles(); c++){
            if (c < m_consoles.size()){
                //  Active: serialize from live session
                array.push_back(m_consoles[c]->to_json());
            } else {
                //  Inactive: use cached JSON
                array.push_back(m_option.get_json(c).clone());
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
    set_active_consoles(m_option.active_consoles());
}




}
}
