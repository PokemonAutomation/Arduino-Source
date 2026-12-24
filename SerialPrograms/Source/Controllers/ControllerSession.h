/*  Controller Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Controllers_ControllerSession_H
#define PokemonAutomation_Controllers_ControllerSession_H

#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/ListenerSet.h"
#include "Common/Cpp/UiWrapper.h"
#include "Controller.h"
#include "ControllerDescriptor.h"
#include "ControllerOption.h"
#include "ControllerConnection.h"

namespace PokemonAutomation{



class ControllerSession final
    : public UiState<ControllerSession>
    , private ControllerConnection::StatusListener
{
public:
    struct Listener{
        virtual void ready_changed(bool ready){}
        virtual void descriptor_changed(
            const std::shared_ptr<const ControllerDescriptor>& descriptor
        ){}
        virtual void controller_changed(
            ControllerType controller_type,
            const std::vector<ControllerType>& available_controllers
        ){}
        virtual void post_status_text_changed(const std::string& text){}
        virtual void options_locked(bool locked){}
    };

    void add_listener(Listener& listener);
    void remove_listener(Listener& listener);


public:
    ~ControllerSession();
    ControllerSession(
        Logger& logger,
        bool default_enable_mode,
        std::optional<size_t> index
    );


public:
    Logger& logger(){
        return m_logger;
    }
    std::vector<ControllerType> available_controllers() const;

    //  Filters the connection's controller list for display: the
    //  released controllers are always shown; anything else (the S2
    //  targets and future additions) is shown only when the program
    //  is running with a developer token.
    static std::vector<ControllerType> filter_controllers_for_display(
        const std::vector<ControllerType>& controllers
    );

    void save(ControllerOption& option) const;
    void load(const ControllerOption& option);

    bool input_enabled() const;
    void set_input_enabled(bool enabled);

    bool ready() const;
    ControllerConnection::Status connection_status() const;

    std::shared_ptr<const ControllerDescriptor> descriptor() const;

    //  Locked accessor for the option's descriptor cache. (The option itself
    //  is private; all access goes through locked methods.)
    std::shared_ptr<const ControllerDescriptor> get_descriptor_from_cache(ControllerInterface interface_type) const{
        ReadSpinLock lg(m_state_lock);
        return m_option.get_descriptor_from_cache(interface_type);
    }
    ControllerClass controller_class() const noexcept;
    ControllerType controller_type() const noexcept;
    std::string status_text() const;

    std::optional<size_t> index() const{
        return m_index;
    }
    AbstractController* controller() const;


public:
    //  Empty String: User input is allowed.
    //  Non-empty String: User input is blocked. The string is the reason.
    std::string user_input_blocked() const;
    void set_user_input_blocked(std::string disallow_reason);

    bool options_locked() const;
    void set_options_locked(bool locked);


public:
    bool set_interface(ControllerInterface controller_interface);
    bool set_device(const std::shared_ptr<const ControllerDescriptor>& device);
    bool set_controller(ControllerType controller_type);


public:
    //  Returns empty string on success. Otherwise returns error message.
    std::string reset(bool clear_settings);

    //  Try to run the following lambda on the underlying controller type.
    //  Returns empty string if successful. Otherwise returns error message.
    template <typename ControllerType, typename Lambda>
    std::string try_run(Lambda&& function) noexcept{
        ReadSpinLock lg(m_state_lock);
        if (!m_option.m_enable_input){
            return "";
        }
        if (!m_controller){
            return "Controller is null.";
        }
        try{
            //  This will be a cross-cast in most cases.
            ControllerType* child = dynamic_cast<ControllerType*>(m_controller.get());
            if (child == nullptr){
                m_logger.log("ControllerSession::try_run(): Incompatible controller type cast.", COLOR_RED);
                return "Incompatible controller type cast.";
            }
            if (!m_user_input_disallow_reason.empty()){
                return m_user_input_disallow_reason;
            }
            function(*child);
        }catch (Exception& e){
            return e.to_str();
        }catch (...){
            return "Unknown exception.";
        }
        return "";
    }


private:
    void make_controller(
        std::optional<ControllerType> change_controller,
        bool clear_settings
    );

//    virtual void pre_connection_not_ready(ControllerConnection& connection) override;
    virtual void post_connection_ready(ControllerConnection& connection) override;
    virtual void status_text_changed(
        ControllerConnection& connection,
        const std::string& text
    ) override;
    virtual void on_error(
        ControllerConnection& connection,
        const std::string& text
    ) override;

    void signal_ready_changed(bool ready);
    void signal_descriptor_changed(
        const std::shared_ptr<const ControllerDescriptor>& descriptor
    );
    void signal_controller_changed(
        ControllerType controller_type,
        const std::vector<ControllerType>& available_controllers
    );
    void signal_status_text_changed(const std::string& text);
    void signal_options_locked(bool locked);


private:
    Logger& m_logger;
    ControllerOption m_option;
    std::optional<size_t> m_index;

    Mutex m_reset_lock;
    mutable SpinLock m_state_lock;

    bool m_options_locked;
    std::string m_user_input_disallow_reason;

    SpinLock m_message_lock;
    std::string m_controller_error;

    //  Next Reset
    std::optional<ControllerType> m_change_controller_on_ready;

    std::shared_ptr<const ControllerDescriptor> m_descriptor;
    std::unique_ptr<ControllerConnection> m_connection;
    std::unique_ptr<AbstractController> m_controller;

    ListenerSet<Listener> m_listeners;
};




}
#endif
