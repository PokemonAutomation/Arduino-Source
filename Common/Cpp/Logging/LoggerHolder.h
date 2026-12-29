/*  Logger Holder
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Logging_LoggerHolder_H
#define PokemonAutomation_Logging_LoggerHolder_H

#include <string>
#include <utility>
#include "Common/Cpp/Color.h"
#include "AbstractLogger.h"
#include "LogLevel.h"

namespace PokemonAutomation{


//  Holds a `Logger` and passes log lines to it. Inherit it to give a class logging methods
//  methods directly:
//    - Logger& logger()
//    - void log(...)
//    - void log_verbose(...)
//    - void log_debug(...)
//    - void log_info(...)
//    - void log_warning(...)
//    - void log_error(...)
//    - void log_critical(...)
class LoggerHolder{
public:
    explicit LoggerHolder(Logger& logger) : m_logger(logger){}

    Logger& logger(){ return m_logger; }

    //  Same as the `Logger::log()` methods.
    void log(const std::string& msg, Color color = Color(), LogLevel level = LogLevel::Info){
        m_logger.log(msg, color, level);
    }
    void log(std::string&& msg, Color color = Color(), LogLevel level = LogLevel::Info){
        m_logger.log(std::move(msg), color, level);
    }
    void log(const char* msg, Color color = Color(), LogLevel level = LogLevel::Info){
        m_logger.log(msg, color, level);
    }
    void log(const std::string& msg, LogLevel level){
        m_logger.log(msg, level);
    }

    void log_verbose(const std::string& msg){
        m_logger.verbose(msg);
    }
    void log_verbose(const std::string& msg, Color color){
        m_logger.verbose(msg, color);
    }
    void log_debug(const std::string& msg){
        m_logger.debug(msg);
    }
    void log_debug(const std::string& msg, Color color){
        m_logger.debug(msg, color);
    }
    void log_info(const std::string& msg){
        m_logger.info(msg);
    }
    void log_info(const std::string& msg, Color color){
        m_logger.info(msg, color);
    }
    void log_warning(const std::string& msg){
        m_logger.warning(msg);
    }
    void log_warning(const std::string& msg, Color color){
        m_logger.warning(msg, color);
    }
    void log_error(const std::string& msg){
        m_logger.error(msg);
    }
    void log_error(const std::string& msg, Color color){
        m_logger.error(msg, color);
    }
    void log_critical(const std::string& msg){
        m_logger.critical(msg);
    }
    void log_critical(const std::string& msg, Color color){
        m_logger.critical(msg, color);
    }

private:
    Logger& m_logger;
};


}
#endif
