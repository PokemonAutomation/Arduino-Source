/*  Multi-Output Logger
 *
 *  From: https://github.com/PokemonAutomation/
 */

#ifndef PokemonAutomation_Logging_MultiOutputLogger_H
#define PokemonAutomation_Logging_MultiOutputLogger_H

#include "Common/Cpp/ListenerSet.h"
#include "AbstractLogger.h"

namespace PokemonAutomation{



class MultiOutputLogger : public Logger{
public:
    MultiOutputLogger()
        : m_listeners(true)
    {}

    void add_listener(Logger& logger){
        m_listeners.add(logger);
    }
    void remove_listener(Logger& logger){
        m_listeners.remove(logger);
    }

public:
    //  Send the line, with its color and level, to every listener.
    //  The casts pick which `Logger::log()` overload to call.
    virtual void log(
        const std::string& msg,
        Color color = Color(),
        LogLevel level = LogLevel::Info
    ) override{
        m_listeners.run_method(
            (void (Logger::*)(const std::string&, Color, LogLevel))&Logger::log,
            msg, color, level
        );
    }
    virtual void log(
        const char* msg,
        Color color = Color(),
        LogLevel level = LogLevel::Info
    ) override{
        m_listeners.run_method(
            (void (Logger::*)(const char* msg, Color, LogLevel))&Logger::log,
            msg, color, level
        );
    }


private:
    ListenerSet<Logger> m_listeners;
};



}
#endif
