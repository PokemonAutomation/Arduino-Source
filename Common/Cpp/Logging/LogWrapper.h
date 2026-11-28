/*  Log Wrapper
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_Logging_LogWrapper_H
#define PokemonAutomation_Logging_LogWrapper_H

#include <format>
#include <utility>
#include "Common/Cpp/Color.h"
#include "AbstractLogger.h"
#include "LogLevel.h"

namespace PokemonAutomation{


// Holds a `Logger` and passes log lines to it. Inherit it to give a class the log methods
// of `Logger`:
// - Logger& logger()
// - void log(...)
// - void log_verbose(...)
// - void log_debug(...)
// - void log_info(...)
// - void log_warning(...)
// - void log_error(...)
// - void log_critical(...)
class LogWrapper{
public:
    explicit LogWrapper(Logger& logger) : m_logger(logger){}

    Logger& logger(){ return m_logger; }

    // Call one of the `Logger::log()` methods with these arguments.
    template <class... Args>
    void log(Args&&... args){
        m_logger.log(std::forward<Args>(args)...);
    }

    template <typename... Args>
    void log_verbose(std::format_string<Args...> format, Args&&... args){
        m_logger.verbose(format, std::forward<Args>(args)...);
    }
    template <typename... Args>
    void log_verbose(Color color, std::format_string<Args...> format, Args&&... args){
        m_logger.verbose(color, format, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void log_debug(std::format_string<Args...> format, Args&&... args){
        m_logger.debug(format, std::forward<Args>(args)...);
    }
    template <typename... Args>
    void log_debug(Color color, std::format_string<Args...> format, Args&&... args){
        m_logger.debug(color, format, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void log_info(std::format_string<Args...> format, Args&&... args){
        m_logger.info(format, std::forward<Args>(args)...);
    }
    template <typename... Args>
    void log_info(Color color, std::format_string<Args...> format, Args&&... args){
        m_logger.info(color, format, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void log_warning(std::format_string<Args...> format, Args&&... args){
        m_logger.warning(format, std::forward<Args>(args)...);
    }
    template <typename... Args>
    void log_warning(Color color, std::format_string<Args...> format, Args&&... args){
        m_logger.warning(color, format, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void log_error(std::format_string<Args...> format, Args&&... args){
        m_logger.error(format, std::forward<Args>(args)...);
    }
    template <typename... Args>
    void log_error(Color color, std::format_string<Args...> format, Args&&... args){
        m_logger.error(color, format, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void log_critical(std::format_string<Args...> format, Args&&... args){
        m_logger.critical(format, std::forward<Args>(args)...);
    }
    template <typename... Args>
    void log_critical(Color color, std::format_string<Args...> format, Args&&... args){
        m_logger.critical(color, format, std::forward<Args>(args)...);
    }

private:
    Logger& m_logger;
};


}
#endif
