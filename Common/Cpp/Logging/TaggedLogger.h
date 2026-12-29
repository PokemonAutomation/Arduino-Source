/*  Tagged Logger
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  A logger wrapper that prepends a timestamp and tag to each log message.
 *  Useful for categorizing log output from different components.
 */

#ifndef PokemonAutomation_Logging_TaggedLogger_H
#define PokemonAutomation_Logging_TaggedLogger_H

#include <string>
#include "AbstractLogger.h"

namespace PokemonAutomation{


//  Wrapper around another logger to prepend the log level, timestamp and tag strings to
//  each message.
//  Format: "<level letter><timestamp> - [<tags>]: <message>"
//
//  Example usage:
//    FileLogger file_logger(config);
//    TaggedLogger tagged(file_logger, "Network");
//    tagged.log("Connection established");
//    // Output: "I2024-01-15 10:30:45.123 - [Network]: Connection established"
//    tagged.log("Connection lost", LogLevel::Warning);
//    // Output: "W2024-01-15 10:30:46.456 - [Network]: Connection lost"
class TaggedLogger : public Logger{
public:
    //  Construct a TaggedLogger that wraps the given base logger.
    //  All log messages will be prefixed with their log level, a timestamp and the given tags.
    TaggedLogger(Logger& logger, const std::string& tag);

    //  Constructs a TaggedLogger from an existing one by appending another tag.
    TaggedLogger(TaggedLogger& logger, const std::string& tag);

    //  Get the underlying base logger.
    Logger& base_logger(){ return m_logger; }

    //  Keep the other `Logger::log()` overloads callable on a `TaggedLogger`,
    //  e.g. `log(msg, LogLevel::Debug)`. Declaring `log()` below would hide them.
    using Logger::log;

    //  Logger interface: prepends the log level letter, timestamp and tag, then forwards the
    //  line, with its color and level, to the base logger.
    virtual void log(
        const std::string& msg,
        Color color = Color(),
        LogLevel level = LogLevel::Info
    ) override;

private:
    Logger& m_logger;
    std::string m_tags;
};


}
#endif
