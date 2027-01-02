/*  PABotBase2 Command Queue
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Controllers_PABotBase2_CommandQueue_H
#define PokemonAutomation_Controllers_PABotBase2_CommandQueue_H

#include <map>
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/StreamConnections/PushingStreamConnections.h"
#include "Common/PABotBase2/PABotBase2_MessageProtocol.h"
#include "Common/PABotBase2/PABotBase2CC_MessageDumper.h"
#include "PABotBase2_MessageHandler.h"

namespace PokemonAutomation{
namespace PABotBase2{



class CommandQueueManager final : public Cancellable{
public:
    CommandQueueManager(
        Logger& logger,
        CancellableScope& scope,
        ReliableStreamConnectionPushing& connection,
        const MessageLogger& message_loggers
    )
        : m_logger(logger)
        , m_connection(connection)
        , m_message_loggers(message_loggers)
    {
        attach(scope);
    }
    ~CommandQueueManager(){
        detach();
    }

    void set_command_queue_size(uint8_t command_queue_size);

    virtual bool cancel(std::exception_ptr exception) noexcept override;


public:
    enum CancelResult{
        SUCCESS,
        BUFFER_FULL,
        SUPPRESSED_DUPLICATE,
    };

    void wait_for_all(Cancellable* cancellable);
    void wait_for_command_finish(Cancellable* cancellable, uint8_t id);

    CancelResult send_cancel() noexcept;
    CancelResult send_replace_on_next() noexcept;

    //  Call after "send_cancel()". Blocks until the device has acked the
    //  cancel (and everything sent before it) or until the timeout.
    //  Returns true if acked. Throws if the connection is dead.
    bool wait_for_cancel(WallDuration timeout);

    uint8_t send_command(Cancellable* cancellable, MessageHeader& command);
    void report_command_finished(const MessageHeader& finished_message);


private:
    bool try_push_pending_specials() noexcept;

    friend class Test_CommandQueue;
    class Waiter{
    public:
        Waiter(CommandQueueManager& queue, Cancellable* cancellable);
        ~Waiter();

        void throw_if_cancelled();
        void wait();

    private:
        struct Listener final : Cancellable::CancelListener{
            explicit Listener(CommandQueueManager& p_queue) : queue(p_queue) {}
            virtual void on_cancellable_cancel(Cancellable&, std::exception_ptr) override;
            CommandQueueManager& queue;
        };

        Listener m_listener;
        Cancellable* m_cancellable;
        bool m_registered = false;
        std::unique_lock<Mutex> m_lock;
    };


private:
    Logger& m_logger;
    ReliableStreamConnectionPushing& m_connection;
    const MessageLogger& m_message_loggers;

    mutable Mutex m_lock;
    ConditionVariable m_cv;
    uint8_t m_command_queue_size = 4;
    uint8_t m_command_seqnum = 0;

    uint8_t m_pending_special = PABB2_MESSAGE_OPCODE_INVALID;

    SpinLock m_pending_commands_lock;
    struct CommandHandle{
        bool finished = false;
        uint32_t device_timestamp = 0;
    };
    std::map<uint8_t, std::shared_ptr<CommandHandle>> m_pending_commands;
};




}
}
#endif
