/*  Tagged Logger
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Time.h"
#include "TaggedLogger.h"
#include <format>

namespace PokemonAutomation{


TaggedLogger::TaggedLogger(Logger& logger, const std::string& tag)
    : m_logger(logger)
{
    m_tags = "[" + tag + "]";
}
TaggedLogger::TaggedLogger(TaggedLogger& logger, const std::string& tag)
    : m_logger(logger.base_logger())
    , m_tags(logger.m_tags)
{
    m_tags = logger.m_tags + "[" + tag + "]";
}

void TaggedLogger::log(const std::string& msg, Color color, LogLevel level){
    std::string str = std::format("{}{} - {}: {}", log_level_to_letter(level),
        current_time_to_str(), m_tags, msg);
    m_logger.log(std::move(str), color, level);
}


}
