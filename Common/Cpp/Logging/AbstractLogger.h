/*  Abstract Logger
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_AbstractLogger_H
#define PokemonAutomation_AbstractLogger_H

#include <string>
#include "Common/Cpp/Color.h"
#include "LogLevel.h"

namespace PokemonAutomation{


//  One log line: its text, the color to show it in, and its level (how important it
//  is).
struct LogLine{
    Color color;
    std::string text;
    LogLevel level = LogLevel::Info;
};


//  Abstract base class as a logger interface.
class Logger{
public:
    //  Abstract function for logging one line.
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

    //  Log a line at `level`, in the level's color from `log_level_color()`, e.g.
    //   logger.log("Unable to read the stat box.", LogLevel::Error);   // red
    inline void log(const std::string& msg, LogLevel level){
        log(msg, log_level_color(level), level);
    }

    //  Per-log-level methods below, e.g.
    //   logger.warning("Did not find the stat box.");          // orange
    //   logger.info("Found the stat box.", COLOR_BLUE);        // blue

    inline void verbose(const std::string& msg){
        log(msg, LogLevel::Verbose);
    }
    inline void verbose(const std::string& msg, Color color){
        log(msg, color, LogLevel::Verbose);
    }
    inline void debug(const std::string& msg){
        log(msg, LogLevel::Debug);
    }
    inline void debug(const std::string& msg, Color color){
        log(msg, color, LogLevel::Debug);
    }
    inline void info(const std::string& msg){
        log(msg, LogLevel::Info);
    }
    inline void info(const std::string& msg, Color color){
        log(msg, color, LogLevel::Info);
    }
    inline void warning(const std::string& msg){
        log(msg, LogLevel::Warning);
    }
    inline void warning(const std::string& msg, Color color){
        log(msg, color, LogLevel::Warning);
    }
    inline void error(const std::string& msg){
        log(msg, LogLevel::Error);
    }
    inline void error(const std::string& msg, Color color){
        log(msg, color, LogLevel::Error);
    }
    inline void critical(const std::string& msg){
        log(msg, LogLevel::Critical);
    }
    inline void critical(const std::string& msg, Color color){
        log(msg, color, LogLevel::Critical);
    }
};


}
#endif
