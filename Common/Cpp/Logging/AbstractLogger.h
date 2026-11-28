/*  Abstract Logger
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_AbstractLogger_H
#define PokemonAutomation_AbstractLogger_H

#include <format>
#include <string>
#include <utility>
#include "Common/Cpp/Color.h"
#include "LogLevel.h"

namespace PokemonAutomation{


// One log line: its text, the color to show it in, and its level (how important it
// is).
struct LogLine{
    Color color;
    std::string text;
    LogLevel level = LogLevel::Info;
};


// Abstract base class as a logger interface.
// Besides the `log()` methods, it has one method per log level that builds the line
// with `std::format()`, e.g.
//   logger.info("Read {} at {:.2f}", name, x);
//   logger.warning("Retry {} of {}", attempt, max_attempts);   // orange
class Logger{
public:
    // Abstract function for logging one line.
    virtual void log(
        const std::string& msg,
        Color color = Color(),
        LogLevel level = LogLevel::Info
    ) = 0;

    virtual void log(
        std::string&& msg,
        Color color = Color(),
        LogLevel level = LogLevel::Info
    ){
        log((const std::string&)msg, color, level);
    }
    virtual void log(
        const char* msg,
        Color color = Color(),
        LogLevel level = LogLevel::Info
    ){
        log(std::string(msg), color, level);
    }

    // Log a line at `level` with appropriate color.
    void log(const std::string& msg, LogLevel level){
        log(msg, log_level_color(level), level);
    }

    template <typename... Args>
    void verbose(std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), LogLevel::Verbose);
    }
    template <typename... Args>
    void verbose(Color color, std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), color, LogLevel::Verbose);
    }

    template <typename... Args>
    void debug(std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), LogLevel::Debug);
    }
    template <typename... Args>
    void debug(Color color, std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), color, LogLevel::Debug);
    }

    template <typename... Args>
    void info(std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), LogLevel::Info);
    }
    template <typename... Args>
    void info(Color color, std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), color, LogLevel::Info);
    }

    template <typename... Args>
    void warning(std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), LogLevel::Warning);
    }
    template <typename... Args>
    void warning(Color color, std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), color, LogLevel::Warning);
    }

    template <typename... Args>
    void error(std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), LogLevel::Error);
    }
    template <typename... Args>
    void error(Color color, std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), color, LogLevel::Error);
    }

    template <typename... Args>
    void critical(std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), LogLevel::Critical);
    }
    template <typename... Args>
    void critical(Color color, std::format_string<Args...> format, Args&&... args){
        log(std::format(format, std::forward<Args>(args)...), color, LogLevel::Critical);
    }
};


}
#endif
