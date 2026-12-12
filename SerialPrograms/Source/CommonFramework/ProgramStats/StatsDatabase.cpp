/*  Stats Database
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Filesystem/FileIO.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Time.h"

#include "StatsDatabase.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{

namespace {
//  Guards read-modify-write and load operations on the stats file within this
//  process. Callers must never acquire any other lock while holding this one.
Mutex s_stats_file_lock;
}

const std::map<std::string, std::string> STATS_DATABASE_ALIASES{
    {"Dex Rec Finder", "PokemonSwSh:DexRecFinder"},
    {"Day Skipper (JPN)", "PokemonSwSh:DaySkipperJPN"},
    {"Day Skipper (EU)", "PokemonSwSh:DaySkipperEU"},
    {"Day Skipper (US)", "PokemonSwSh:DaySkipperUS"},
    {"Day Skipper (JPN) - 7.8k", "PokemonSwSh:DaySkipperJPN7p8k"},
    {"Purple Beam Finder", "PokemonSwSh:PurpleBeamFinder"},
    {"Auto-Host Multi-Game", "PokemonSwSh:AutoHostMultiGame"},
    {"Auto-Host Rolling", "PokemonSwSh:AutoHostRolling"},
    {"Stats Reset", "PokemonSwSh:StatsReset"},
    {"Shiny Hunt Autonomous - Regi", "PokemonSwSh:ShinyHuntAutonomousRegi"},
    {"Shiny Hunt Autonomous - Swords Of Justice", "PokemonSwSh:ShinyHuntAutonomousSwordsOfJustice"},
    {"Shiny Hunt Autonomous - Strong Spawn", "PokemonSwSh:ShinyHuntAutonomousStrongSpawn"},
    {"Shiny Hunt Autonomous - Regigigas2", "PokemonSwSh:ShinyHuntAutonomousRegigigas2"},
    {"Shiny Hunt Autonomous - IoA Trade", "PokemonSwSh:ShinyHuntAutonomousIoATrade"},
    {"Shiny Hunt Autonomous - Berry Tree", "PokemonSwSh:ShinyHuntAutonomousBerryTree"},
    {"Shiny Hunt Autonomous - Whistling", "PokemonSwSh:ShinyHuntAutonomousWhistling"},
    {"Shiny Hunt Autonomous - Fishing", "PokemonSwSh:ShinyHuntAutonomousFishing"},
    {"Shiny Hunt Autonomous - Overworld", "PokemonSwSh:ShinyHuntAutonomousOverworld"},
    {"PokemonSV:StatsResetBloodmoon", "PokemonSV:StatsResetEventBattle"},
    {"PokemonLZA:ShinyHunt-Bench", "PokemonLZA:ShinyHunt-BenchSit"},
    {"PokemonLZA:BerryBuyer", "PokemonLZA:StallBuyer"},
    {"PokemonFRLG:LuckyEggFarmer", "PokemonFRLG:HeldItemFarmerSafariZone"},
};



StatLine::StatLine(StatsTracker& tracker)
    : m_time(current_time_to_str())
    , m_stats(tracker.to_str(StatsTracker::SAVE_TO_STATS_FILE))
{}
StatLine::StatLine(const std::string& time, const std::string& stats)
    : m_time(time)
    , m_stats(stats)
{}
StatLine::StatLine(const std::string& line){
    size_t pos = line.find(" - ");
    if (pos == std::string::npos){
        m_time = line;
        return;
    }
    m_time = line.substr(0, pos);

    const char* ptr = line.c_str() + pos + 3;

    //  Skip to stats.
    while (true){
        char ch = *ptr;
        if (ch < 32) return;
        if (('A' <= ch && ch <= 'Z') || ('a' <= ch && ch <= 'z')) break;
        ptr++;
    }

    m_stats = ptr;
}
std::string StatLine::to_str() const{
    return m_time + " - " + m_stats;
#if 0
    std::string str = m_time + " - ";
    str += m_tracker
        ? m_tracker->to_str()
        : m_stats;
    return m_time + " - " +
        (m_tracker ? m_tracker->to_str() : m_stats);
#endif
}




void StatList::operator+=(StatsTracker& tracker){
    m_list.emplace_back(tracker);
}
void StatList::operator+=(const std::string& line){
    m_list.emplace_back(line);
}
void StatList::append_stats(const std::string& stats){
    m_list.emplace_back(current_time_to_str(), stats);
}
std::string StatList::to_str() const{
    std::string str;
    for (const StatLine& line : m_list){
        str += line.to_str();
        str += "\r\n";
    }
    return str;
}

void StatList::aggregate(StatsTracker& tracker) const{
    for (const StatLine& line : m_list){
        tracker.parse_and_append_line(line.stats());
//        cout << tracker.to_str() << endl;
    }
}




#if 0
StatList* StatSet::find(const std::string& label){
    auto iter = m_data.find(label);
    return iter == m_data.end()
        ? nullptr
        : &iter->second;
}
#endif
StatList& StatSet::operator[](const std::string& identifier){
    return m_data[identifier];
}

std::string StatSet::to_str() const{
    std::string str;
    for (const auto& item : m_data){
        if (item.second.size() == 0){
            continue;
        }
        str += "================================================================================\r\n";
        str += item.first;
        str += "\r\n";
        str += "\r\n";
        str += item.second.to_str();
        str += "\r\n";
    }
    return str;
}

void StatSet::save_to_file(const std::string& filepath){
    //  Serializes stats file I/O within this process so that a save running
    //  outside of any session lock can't interleave with a load or another save.
    std::lock_guard<Mutex> lg(s_stats_file_lock);

    FileIO file(Filesystem::Path(filepath), FileMode::WRITE);
    if (file.is_open()){
        std::string data = to_str();
        file.write(data);
    }
}
void StatSet::open_from_file(const std::string& filepath){
    std::lock_guard<Mutex> lg(s_stats_file_lock);

    std::string str;
    if (!file_to_string(filepath, str)){
        return;
    }

    load_from_string(str.c_str());
}

bool StatSet::update_file(
    const std::string& filepath,
    const std::string& identifier,
    StatsTracker& tracker
){
    return update_file(filepath, identifier, tracker.to_str(StatsTracker::SAVE_TO_STATS_FILE));
}

bool StatSet::update_file(
    const std::string& filepath,
    const std::string& identifier,
    const std::string& stats
){
    std::lock_guard<Mutex> lg(s_stats_file_lock);

    std::string data;
    if (Filesystem::exists(filepath) && !file_to_string(filepath, data)){
        return false;
    }

    StatSet set;
    set.load_from_string(data.c_str());

    set[identifier].append_stats(stats);

    data = set.to_str();
    FileIO file(Filesystem::Path(filepath), FileMode::WRITE);
    if (!file.is_open()){
        return false;
    }

    return file.write(data.data(), data.size()) == data.size();
}


bool StatSet::get_line(std::string& line, const char*& ptr){
    line.clear();
    for (;; ptr++){
        char ch = *ptr;
        if (ch == '\0'){
//            cout << line << endl;
            ptr++;
            return false;
        }
        if (ch == '\r'){
            continue;
        }
        if (ch == '\n'){
//            cout << line << endl;
            ptr++;
            return true;
        }
        line += ch;
    }
}
void StatSet::load_from_string(const char* ptr){
    m_data.clear();

    //  Find first section.
    while (true){
        std::string line;
        if (!get_line(line, ptr)){
            return;
        }
        if (line[0] == '='){
            break;
        }
    }

    while (true){
        std::string line;
        if (!get_line(line, ptr)){
            return;
        }
        if (line.empty()){
            continue;
        }

        auto iter = STATS_DATABASE_ALIASES.find(line);
        if (iter != STATS_DATABASE_ALIASES.end()){
            line = iter->second;
        }

        StatList& program = m_data[line];
        while (true){
            if (!get_line(line, ptr)){
                return;
            }
            if (line.empty()){
                continue;
            }
            if (line[0] == '='){
                break;
            }
            program += line;
        }
    }
}









}

