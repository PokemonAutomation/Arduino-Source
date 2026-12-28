/*  Log Level
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  How important a log line is, and helpers to name and color each level.
 *  `Logger` (AbstractLogger.h) takes a level with each line.
 */

#ifndef PokemonAutomation_Logging_LogLevel_H
#define PokemonAutomation_Logging_LogLevel_H

#include <string>
#include <optional>
#include "Common/Cpp/Color.h"

namespace PokemonAutomation{


//  How important a log line is, from least to most important.
//  The names are PascalCase: an all-caps `ERROR` would clash with the `ERROR` macro of
//  the Windows headers.
enum class LogLevel{
    //  Finer details than Debug, logged on every small step. They flood the log even
    //  when debugging, so only turn them on to follow one step closely.
    Verbose,
    //  Details useful to debug a problem, e.g. the result of every OCR read or image
    //  match, or which asset file is loaded.
    Debug,
    //  What the program is doing, e.g. which program starts and what high level steps
    //  it takes.
    Info,
    //  Something unexpected that the program can handle, e.g. a retry or a skipped test.
    //  If the same warning appears frequently, it is a sign this should be fixed and the
    //  devs should be notified.
    Warning,
    //  Something failed, e.g. an operation cannot finish, or a test fails. The devs should
    //  address this in future.
    Error,
    //  A failure the program cannot recover from, e.g. memory corruption.
    Critical,
};


//  Return the lowercase name of `level`, e.g. "warning" for `LogLevel::Warning`.
//  The command-line option `--log-level` takes these names.
const char* log_level_to_str(LogLevel level);

//  Return the one-letter code of `level`: 'V', 'D', 'I', 'W', 'E' or 'C', e.g. 'W' for
//  `LogLevel::Warning`.
char log_level_to_letter(LogLevel level);

//  Return all level names from least to most important, e.g.
//  "verbose, debug, info, warning, error, critical". For help and error messages.
std::string all_log_level_names();

//  Parse a name from `log_level_to_str()`, e.g. "warning" -> `LogLevel::Warning`.
//  Return std::nullopt if `name` is not a level name.
std::optional<LogLevel> parse_log_level(const std::string& name);

//  Return the color of a line at `level` when the caller does not choose one:
//  orange for Warning, red for Error and Critical, and default text color
//  (`Color()`) for the rest.
//  Loggers call this function to set log level color.
Color log_level_color(LogLevel level);


}
#endif
