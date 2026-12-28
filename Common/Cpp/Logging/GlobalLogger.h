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
class FileLogger;


//  Return the global logger whose actual class is `MultiOutputLogger` defined 
//  in MultiOutputLogger.h.
//  "raw" here means the returned logger prints the log messages directly, with
//  no tag support or copying the log to stdout.
//
//  For additional tag support or copying the log to stdout, see:
//  SerialPrograms/Source/CommonFramework/Logging/Logger.h.
//
//  The global logger will be initialized in Main.cpp at program startup to add listener
//  `global_last_log_history()`, `global_file_logger()` and the main log GUI window if
//  applicable. Logs sent to the global logger will be passed to all its listeners.
Logger& global_logger_raw();


//  Return the global `LastLogTracker` defined in LastLogTracker.h.
//  This LastLogTracker will be hooked up to `global_logger_raw()` in Main.cpp at program startup
//  so you can get last log lines from the global logger from this `LastLogTracker`.
LastLogTracker& global_last_log_history();

//  Return the global `FileLogger` defined in FileLogger.h.
//  This FileLogger will be hooked up to `global_logger_raw()` by default in Main.cpp at program
//  startup so all the logs in the application are saved to a file on disk.
//
//  To allow different log file definitions for different executables, the definition of this
//  function is not in the Logging library: each executable's main file has their own definition
//  of this function.
FileLogger& global_file_logger();


//  Return the global `MultiOutputLogger` defined in MultiOutputLogger.h.
//  This is the same logger returned from `global_logger_raw()` but with the actual class type,
//  so you can call `MultiOutputLogger.add_listener()` in Main.cpp at program startup
//  to setup multiple log destinations.
MultiOutputLogger& global_multi_logger();


}
#endif
