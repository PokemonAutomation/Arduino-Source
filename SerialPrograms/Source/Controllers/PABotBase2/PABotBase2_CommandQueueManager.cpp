/*  PABotBase2 Command Queue
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <string.h>
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/PABotBase2/PABotBase2CC_MessageDumper.h"
#include "CommonFramework/Logging/Logger.h"
#include "PABotBase2_CommandQueueManager.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace PABotBase2{


void CommandQueueManager::set_command_queue_size(uint8_t command_queue_size){
    {
        std::unique_lock<Mutex> lg(m_lock);
        m_command_queue_size = command_queue_size;
    }
    m_cv.notify_all();
}


bool CommandQueueManager::cancel(std::exception_ptr exception) noexcept{
    bool ret = Cancellable::cancel(std::move(exception));
    {
        std::lock_guard<Mutex> lg(m_lock);
#if 0
        try{
            send_cancel(std::chrono::milliseconds(100));
        }catch (...){}
#endif
    }
    m_cv.notify_all();
    return ret;
}


void CommandQueueManager::wait_for_all(Cancellable* cancellable){
    Waiter waiter(*this, cancellable);
    while (!m_pending_commands.empty()){
        waiter.throw_if_cancelled();
        waiter.wait();
    }
}


void CommandQueueManager::wait_for_command_finish(Cancellable* cancellable, uint8_t id){
    Waiter waiter(*this, cancellable);
    while (true){
        waiter.throw_if_cancelled();

        //  Command doesn't exist.
        auto iter = m_pending_commands.find(id);
        if (iter == m_pending_commands.end()){
            return;
        }

        waiter.wait();
    }
}

CommandQueueManager::CancelResult CommandQueueManager::send_cancel() noexcept{
    bool success;
    {
        std::unique_lock<Mutex> lg(m_lock);
        if (m_pending_special == PABB2_MESSAGE_OPCODE_CQ_CANCEL ||
            m_pending_commands.empty()
        ){
            return CancelResult::SUPPRESSED_DUPLICATE;
        }
        m_pending_special = PABB2_MESSAGE_OPCODE_CQ_CANCEL;
        success = try_push_pending_specials();
    }
    if (success){
        m_cv.notify_all();
        m_logger.log("cancel_all_commands()", COLOR_DARKGREEN);
        return CancelResult::SUCCESS;
    }
    m_logger.log("cancel_all_commands() - Buffer Full", COLOR_RED);
    return CancelResult::BUFFER_FULL;
}


bool CommandQueueManager::wait_for_cancel(WallDuration timeout){
    WallClock deadline = current_time() + timeout;
    {
        std::unique_lock<Mutex> lg(m_lock);

        //  If "send_cancel()" hit a full buffer, the cancel hasn't been sent
        //  yet. Keep retrying as the device acks what's in flight.
        while (m_pending_special == PABB2_MESSAGE_OPCODE_CQ_CANCEL &&
            !try_push_pending_specials()
        ){
            WallClock now = current_time();
            if (now >= deadline){
                m_logger.log("wait_for_cancel(): Timed out sending the cancel.", COLOR_RED);
                return false;
            }
            lg.unlock();
            m_connection.wait_for_pending(deadline - now);
            lg.lock();
        }
    }
    m_cv.notify_all();

    //  The device acks a packet once it lands in its receive buffer. Commands
    //  are processed in order, so anything sent after this is behind the cancel.
    WallClock now = current_time();
    if (m_connection.wait_for_pending(now < deadline ? deadline - now : WallDuration::zero())){
        return true;
    }
    m_logger.log("wait_for_cancel(): Timed out waiting for the device to ack the cancel.", COLOR_RED);
    return false;
}


CommandQueueManager::CancelResult CommandQueueManager::send_replace_on_next() noexcept{
    bool success;
    {
        std::unique_lock<Mutex> lg(m_lock);
        if (m_pending_special != PABB2_MESSAGE_OPCODE_CQ_CANCEL){
            m_pending_special = PABB2_MESSAGE_OPCODE_CQ_REPLACE_ON_NEXT;
        }
        if (m_pending_special == PABB2_MESSAGE_OPCODE_CQ_CANCEL ||
            m_pending_special == PABB2_MESSAGE_OPCODE_CQ_REPLACE_ON_NEXT ||
            m_pending_commands.empty()
        ){
            return CancelResult::SUPPRESSED_DUPLICATE;
        }
        success = try_push_pending_specials();
    }
    if (success){
        m_cv.notify_all();
        m_logger.log("replace_on_next_command()", COLOR_DARKGREEN);
        return CancelResult::SUCCESS;
    }
    m_logger.log("replace_on_next_command() - Buffer Full", COLOR_RED);
    return CancelResult::BUFFER_FULL;
}


uint8_t CommandQueueManager::send_command(Cancellable* cancellable, MessageHeader& command){
    {
        bool need_to_wait = false;
        Waiter waiter(*this, cancellable);
        try_push_pending_specials();
        while (true){
            if (need_to_wait){
                waiter.wait();
            }
            need_to_wait = true;
            waiter.throw_if_cancelled();

            if (m_pending_commands.size() >= m_command_queue_size){
                continue;
            }

//            cout << "Send: " << (unsigned)m_command_seqnum << ", queue size = " << m_pending_commands.size() << endl;
            command.id = m_command_seqnum;

            //  Wait until the slot is available.
            bool success = m_pending_commands.emplace(
                command.id,
                std::make_shared<CommandHandle>()
            ).second;
            if (!success){
                continue;
            }

            m_lock.unlock();
            try{
                m_connection.reliable_send_all_or_nothing(
                    cancellable,
                    &command, command.message_bytes
                );
            }catch (...){
                m_lock.lock();
                m_pending_commands.erase(command.id);
                throw;
            }
            m_lock.lock();

            m_command_seqnum++;
            break;
        }
    }
//    cout << "Post send 0: " << (unsigned)command.id << endl;
    m_message_loggers.log_send(m_logger, LOG_EVERYTHING(), &command);
//    cout << "Post send 1: " << (unsigned)command.id << endl;
    m_cv.notify_all();
    return command.id;
}


void CommandQueueManager::report_command_finished(const MessageHeader& finished_message){
    {
        std::lock_guard<Mutex> lg(m_lock);
//        cout << "Done: " << (unsigned)finished_message.id << endl;
        auto iter = m_pending_commands.find(finished_message.id);
        if (iter == m_pending_commands.end()){
            m_logger.log("[MLC]: Received command finish for unknown ID: " + std::to_string(finished_message.id));
            return;
        }
        iter->second->finished = true;
        memcpy(
            &iter->second->device_timestamp,
            &((const Message_u32&)finished_message).data,
            sizeof(uint32_t)
        );
        m_pending_commands.erase(iter);
        try_push_pending_specials();
    }
    m_cv.notify_all();
}


bool CommandQueueManager::try_push_pending_specials() noexcept{
    //  Must call under lock.
    if (m_pending_special == PABB2_MESSAGE_OPCODE_INVALID){
        return false;
    }

    MessageHeader message;
    message.message_bytes = sizeof(MessageHeader);
    message.opcode = m_pending_special;
    message.id = 0;

    m_lock.unlock();

    bool sent = false;
    try{
        sent = m_connection.reliable_send_all_or_nothing(
            nullptr,
            &message, message.message_bytes,
            current_time()
        );
    }catch (...){}

    m_lock.lock();

    if (!sent){
        return false;
    }

    m_pending_special = PABB2_MESSAGE_OPCODE_INVALID;
    m_pending_commands.clear();

    m_message_loggers.log_send(m_logger, LOG_EVERYTHING(), &message);
    return true;
}


CommandQueueManager::Waiter::Waiter(CommandQueueManager& queue, Cancellable* cancellable)
    : m_listener(queue)
    , m_cancellable(cancellable)
    , m_lock(queue.m_lock)
{}
CommandQueueManager::Waiter::~Waiter(){
    if (m_registered){
        //  Removal waits for any callback using this listener.
        if (m_lock.owns_lock()){
            m_lock.unlock();
        }
        m_cancellable->remove_cancel_listener(m_listener);
    }
}

void CommandQueueManager::Waiter::Listener::on_cancellable_cancel(Cancellable&, std::exception_ptr){
    //  The waiter holds this lock from its cancellation check until wait()
    //  atomically releases it and starts waiting.
    {
        std::lock_guard<Mutex> lg(queue.m_lock);
    }
    queue.m_cv.notify_all();
}

void CommandQueueManager::Waiter::wait(){
    if (m_cancellable && !m_registered){
        //  Each operation needs its own listener, even on the same scope.
        //  Registration can block on a callback that needs the queue lock.
        m_lock.unlock();
        m_registered = m_cancellable->try_add_cancel_listener(m_listener);
        m_lock.lock();

        //  Recheck cancellation and the queue predicate after dropping the
        //  lock. Only a subsequent call with the listener installed can sleep.
        return;
    }
    m_listener.queue.m_cv.wait(m_lock);
}

void CommandQueueManager::Waiter::throw_if_cancelled(){
    //  Reading the reason takes the lock held during listener dispatch.
    if (m_listener.queue.cancelled()){
        m_lock.unlock();
        m_listener.queue.throw_if_cancelled();
    }
    if (m_cancellable && m_cancellable->cancelled()){
        m_lock.unlock();
        m_cancellable->throw_if_cancelled();
    }
}



}
}
