/*  Global Logger
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Provides a global file logger instance for application-wide logging.
 *  This is a Qt-free logger that can be used before Qt is initialized.
 */

#ifndef PokemonAutomation_Logging_GlobalLogger_H
#define PokemonAutomation_Logging_GlobalLogger_H

#include "AbstractLogger.h"

namespace PokemonAutomation{

class LastLogTracker;
class MultiOutputLogger;


// Return the global logger whose actual class is `MultiOutputLogger` defined in MultiOutputLogger.h.
// "raw" here means the returned logger prints the log messages directly, with no tag support
// or copying the log to stdout.
//
// For additional tag support or copying the log to stdout, see:
// SerialPrograms/Source/CommonFramework/Logging/Logger.h.
//
// The global logger will be initialized in Main.cpp at program startup to add listener
// `global_last_log_history()`, `global_file_logger()` and the main log GUI window if
// applicable to receive log lines from the global logger.
Logger& global_logger_raw();


// Return the global `LastLogTracker` defined in LastLogTracker.h.
// This LastLogTracker will be hooked up to `global_logger_raw()` in Main.cpp at program startup
// so you can get last log lines from the global logger from this `LastLogTracker`.
LastLogTracker& global_last_log_history();


// Return the global `MultiOutputLogger` defined in MultiOutputLogger.h.
// Unlike `global_logger_raw()`, this returns the actual class type
// so you can call `MultiOutputLogger.add_listener()` in Main.cpp at program startup
// to setup multiple log destinations.
MultiOutputLogger& global_multi_logger();


}
#endif
