/*  BDSP Blink Recovery Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stddef.h>
#include <stdint.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_RngTools.h"
#include "PokemonBDSP_StateSolver.h"
#include "PokemonBDSP_BlinkRecovery_Tests.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using Pokemon::Xorshift128;
using Pokemon::Xorshift128State;


namespace{


const char* const RECORDS[] = {
    "Fossil_Player_NPC",
    "StarterBedroom_Player",
    "StarterLakefront_Player_Rival",
    "WildEterna_Player",
};


struct BlinkRecord{
    std::vector<std::string> labels;
    std::vector<double> thresholds;
    std::vector<uint8_t> slots;
    uint8_t humanoids = 0;
    double period_seconds = 0;
    WallClock origin;
    Xorshift128State state;
    std::vector<std::vector<BlinkMatchSample>> matches;     //  each eye's match scores
    std::vector<std::vector<BlinkEvent>> saved_blinks;      //  the blinks the program read
};

std::vector<std::string> split_fields(const std::string& text, char separator){
    std::vector<std::string> ret;
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, separator)){
        if (!item.empty() && item.back() == '\r'){
            item.pop_back();
        }
        if (!item.empty()){
            ret.emplace_back(item);
        }
    }
    return ret;
}

//  Returns an error message, or "" if the record loaded.
std::string load_blink_record(const std::string& name, BlinkRecord& record){
    const std::string folder = UNIT_TEST_RESOURCE_PATH() + "PokemonBDSP/BlinkRecovery/" + name + "/";
    if (!std::filesystem::exists(std::filesystem::path(folder + "summary.txt"))){
        return "Missing blink recovery record: " + folder;
    }

    std::map<std::string, std::string> summary;
    {
        std::ifstream file(folder + "summary.txt");
        std::string line;
        while (std::getline(file, line)){
            size_t equals = line.find('=');
            if (equals != std::string::npos){
                summary[line.substr(0, equals)] = line.substr(equals + 1);
            }
        }
    }
    record.labels = split_fields(summary["labels"], ',');
    for (const std::string& item : split_fields(summary["thresholds"], ',')){
        record.thresholds.emplace_back(std::stod(item));
    }
    for (const std::string& item : split_fields(summary["slots"], ',')){
        record.slots.emplace_back((uint8_t)std::stoi(item));
    }
    std::vector<std::string> words = split_fields(summary["state"], ',');
    if (record.labels.empty() || record.thresholds.size() != record.labels.size()
        || record.slots.size() != record.labels.size() || words.size() != 4
    ){
        return "The record's summary.txt is incomplete.";
    }
    record.humanoids = (uint8_t)std::stoi(summary["humanoids"]);
    record.period_seconds = std::stod(summary["period_seconds"]);
    record.origin = WallClock(std::chrono::milliseconds(std::stoll(summary["origin_epoch_ms"])));
    record.state = Xorshift128State(
        (uint32_t)std::stoul(words[0], nullptr, 16), (uint32_t)std::stoul(words[1], nullptr, 16),
        (uint32_t)std::stoul(words[2], nullptr, 16), (uint32_t)std::stoul(words[3], nullptr, 16)
    );

    //  Each eye's match scores: epoch_ms,match
    for (const std::string& label : record.labels){
        std::ifstream file(folder + label + ".csv");
        std::string line;
        std::getline(file, line);
        record.matches.emplace_back();
        while (std::getline(file, line)){
            std::vector<std::string> cells = split_fields(line, ',');
            if (cells.size() == 2){
                record.matches.back().emplace_back(BlinkMatchSample{
                    WallClock(std::chrono::milliseconds(std::stoll(cells[0]))), std::stod(cells[1])
                });
            }
        }
        if (record.matches.back().empty()){
            return "No match scores in " + label + ".csv.";
        }
    }

    //  The blinks the program read: stream,label,seconds,type
    record.saved_blinks.resize(record.labels.size());
    std::ifstream file(folder + "streams.csv");
    std::string line;
    std::getline(file, line);
    while (std::getline(file, line)){
        std::vector<std::string> cells = split_fields(line, ',');
        if (cells.size() == 4){
            size_t stream = (size_t)std::stoul(cells[0]);
            if (stream < record.saved_blinks.size()){
                record.saved_blinks[stream].emplace_back(BlinkEvent{
                    std::stod(cells[2]), cells[3] == "Double" ? BlinkType::Double : BlinkType::Single
                });
            }
        }
    }
    return "";
}


//  The blinks read from some match scores,
//  and the state solved from them, the way the program does it.
struct Replay{
    std::vector<std::vector<BlinkEvent>> streams;
    TickFit fit;
    std::vector<BlinkSample> samples;
    BlinkSolveResult solved;
};

//  Returns an error message, or "" if the blinks could be laid out and solved.
std::string replay_record(
    const BlinkRecord& record,
    const std::vector<std::vector<BlinkMatchSample>>& matches,
    Replay& replay
){
    replay.streams = build_blink_streams(matches, record.thresholds, record.origin);
    size_t longest = 0;
    for (size_t s = 0; s < replay.streams.size(); s++){
        if (replay.streams[s].size() > replay.streams[longest].size()){
            longest = s;
        }
    }
    replay.fit = fit_tick_period(replay.streams[longest]);

    std::string failure;
    if (!build_samples(
        replay.streams, record.slots, record.humanoids, replay.fit.period_seconds,
        replay.samples, failure
    )){
        return "build_samples() failed: " + failure;
    }
    replay.solved = solve_state_from_samples(replay.samples);
    if (!replay.solved.success){
        return "No state was solved: " + replay.solved.failure_reason;
    }
    if (replay.solved.state != record.state){
        return "Expected state " + record.state.to_string()
            + ", solved " + replay.solved.state.to_string() + ".";
    }
    return "";
}


double seconds_after(WallClock origin, const BlinkMatchSample& sample){
    return std::chrono::duration_cast<std::chrono::duration<double>>(sample.timestamp - origin).count();
}

double median_match(const std::vector<BlinkMatchSample>& samples){
    std::vector<double> values;
    for (const BlinkMatchSample& sample : samples){
        values.emplace_back(sample.match);
    }
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

std::string describe(const std::vector<BlinkEvent>& events){
    std::string ret;
    for (const BlinkEvent& event : events){
        ret += std::format("{}{:.3f} {}", ret.empty() ? "" : ", ", event.seconds, blink_type_name(event.type));
    }
    return ret;
}

//  Empty if "events" are the expected blinks, each within "tolerance" seconds.
std::string compare_events(
    const std::vector<BlinkEvent>& events, const std::vector<BlinkEvent>& expected, double tolerance
){
    bool same = events.size() == expected.size();
    for (size_t c = 0; same && c < events.size(); c++){
        same = std::abs(events[c].seconds - expected[c].seconds) <= tolerance
            && events[c].type == expected[c].type;
    }
    if (same){
        return "";
    }
    return "Expected [" + describe(expected) + "], read [" + describe(events) + "].";
}


class Test_TooFewDips : public UnitTest{
public:
    Test_TooFewDips()
        : UnitTest("PokemonBDSP::BlinkExtraction - TooFewDips")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record("StarterBedroom_Player", record);
        if (!error.empty()){
            return error;
        }

        //  Keep the match scores up to just before the blink that would make the 5th dip.
        //  A double blink is two dips.
        const std::vector<BlinkEvent>& blinks = record.saved_blinks[0];
        size_t dips = 0;
        double cut = 0;
        for (const BlinkEvent& blink : blinks){
            size_t more = blink.type == BlinkType::Double ? 2 : 1;
            if (dips + more >= 5){
                cut = blink.seconds + 0.08 - 0.3;
                break;
            }
            dips += more;
        }
        std::vector<BlinkMatchSample> samples;
        for (const BlinkMatchSample& sample : record.matches[0]){
            if (seconds_after(record.origin, sample) < cut){
                samples.emplace_back(sample);
            }
        }

        //  Fewer than 5 dips are not enough to trust.
        BlinkThresholdStats stats;
        double threshold = blink_threshold(samples, &stats);
        if (threshold > 0){
            return std::format("{} dips: expected no threshold, got {}.", stats.dips, threshold);
        }
        return true;
    }
};


//  The same blinks must be read when the light changes slowly,
//  or the eye is covered for longer than a blink.
class Test_LightAndCover : public UnitTest{
public:
    Test_LightAndCover()
        : UnitTest("PokemonBDSP::BlinkExtraction - LightAndCover")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record("StarterBedroom_Player", record);
        if (!error.empty()){
            return error;
        }
        const std::vector<BlinkMatchSample>& matches = record.matches[0];
        double end = seconds_after(record.origin, matches.back());

        //  Fade to half the match by the end, e.g. at sunset.
        //  Read against one resting level for the whole run, this would add blinks.
        std::vector<BlinkMatchSample> fading = matches;
        for (BlinkMatchSample& sample : fading){
            sample.match *= 1.0 - 0.5 * seconds_after(record.origin, sample) / end;
        }

        //  Cover the eye for 1.5 s, in the middle of the first gap of over 4 s between blinks.
        const std::vector<BlinkEvent>& blinks = record.saved_blinks[0];
        double from = -1;
        for (size_t c = 1; c < blinks.size() && from < 0; c++){
            if (blinks[c].seconds - blinks[c - 1].seconds > 4){
                from = blinks[c - 1].seconds + 1.5;
            }
        }
        if (from < 0){
            return "The record has no gap of over 4 s between blinks.";
        }
        std::vector<BlinkMatchSample> covered = matches;
        double low = 0.4 * median_match(matches);
        for (BlinkMatchSample& sample : covered){
            double seconds = seconds_after(record.origin, sample);
            if (seconds > from && seconds < from + 1.5){
                sample.match = low;
            }
        }

        struct Case{
            const char* name;
            const std::vector<BlinkMatchSample>* matches;
        };
        for (const Case& item : {Case{"fading light", &fading}, Case{"eye covered", &covered}}){
            std::vector<std::vector<BlinkEvent>> streams =
                build_blink_streams({*item.matches}, record.thresholds, record.origin);
            error = compare_events(streams[0], blinks, 0.01);
            if (!error.empty()){
                return std::format("{}: {}", item.name, error);
            }
        }
        return true;
    }
};


class Test_BuildSamples : public UnitTest{
public:
    Test_BuildSamples()
        : UnitTest("PokemonBDSP::BlinkExtraction - BuildSamples")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        //  3 humanoids roll each 1 s tick.
        //  Watcher A rolls in slot 2, B in slot 1.
        //  A blinks on ticks 0 and 3, B on tick 1, a little later in the tick.
        std::vector<std::vector<BlinkEvent>> streams{
            {{0.0, BlinkType::Single}, {3.0, BlinkType::Double}},
            {{1.05, BlinkType::Single}},
        };
        std::vector<BlinkSample> samples;
        std::string failure;
        if (!build_samples(streams, {2, 1}, 3, 1.0, samples, failure)){
            return "build_samples() failed: " + failure;
        }

        //  Advances count from the lowest slot (1): A is at 1, 4, 7, 10 and B at 0, 3, 6, 9.
        struct Expected{
            uint64_t advance;
            bool blinked;
            BlinkType type;
        };
        const Expected EXPECTED[] = {
            {0, false, BlinkType::Single},
            {1, true, BlinkType::Single},
            {3, true, BlinkType::Single},
            {4, false, BlinkType::Single},
            {6, false, BlinkType::Single},
            {7, false, BlinkType::Single},
            {9, false, BlinkType::Single},
            {10, true, BlinkType::Double},
        };
        if (samples.size() != std::size(EXPECTED)){
            return std::format("Expected {} samples, got {}.", std::size(EXPECTED), samples.size());
        }
        for (size_t c = 0; c < samples.size(); c++){
            const Expected& want = EXPECTED[c];
            const BlinkSample& got = samples[c];
            if (got.advance != want.advance || got.blinked != want.blinked
                || (want.blinked && got.type != want.type)
            ){
                return std::format(
                    "Sample {}: expected advance {} blinked={}, got advance {} blinked={}.",
                    c, want.advance, want.blinked, got.advance, got.blinked
                );
            }
        }

        //  Layouts that must be refused.
        struct BadLayout{
            const char* name;
            std::vector<std::vector<BlinkEvent>> streams;
            std::vector<uint8_t> slots;
        };
        const BadLayout BAD[] = {
            {"two watchers on one slot", streams, {1, 1}},
            {"a slot past the humanoid count", streams, {3, 0}},
            {"a watcher with no blinks", {streams[0], {}}, {2, 1}},
            {"two blinks on one tick", {{{0.0, BlinkType::Single}, {0.3, BlinkType::Single}}}, {0}},
        };
        for (const BadLayout& bad : BAD){
            if (build_samples(bad.streams, bad.slots, 3, 1.0, samples, failure)){
                return std::format("build_samples() should refuse {}.", bad.name);
            }
        }
        return true;
    }
};


class Test_NumberFromTickStart : public UnitTest{
public:
    Test_NumberFromTickStart()
        : UnitTest("PokemonBDSP::RngTools - NumberFromTickStart")
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const Xorshift128State STATE(0x12345678, 0x9abcdef0, 0x0fedcba9, 0x87654321);

        //  The player rolls last of 6, so the tick starts 1 advance after the player's roll.
        BlinkRecovery recovery;
        recovery.state = STATE;
        recovery.clock.humanoids = 6;
        recovery.clock.anchor_advance = 100;
        number_from_tick_start(recovery, 5);
        Xorshift128 rng(STATE);
        rng.advance(1);
        if (recovery.state != rng.state() || recovery.clock.anchor_advance != 99){
            return std::format(
                "Player in slot 5 of 6: expected the state 1 advance on and anchor 99, got {} and {}.",
                recovery.state.to_string(), recovery.clock.anchor_advance
            );
        }

        //  The player rolls first: nothing changes.
        recovery.state = STATE;
        recovery.clock.anchor_advance = 100;
        number_from_tick_start(recovery, 0);
        if (recovery.state != STATE || recovery.clock.anchor_advance != 100){
            return "Player in slot 0: the state and anchor should not change.";
        }
        return true;
    }
};


//  Each record's match scores are read again and must give the same blinks, tick and state the program found live.
//  Then each blink is hidden in turn, as if the eye watcher missed it.
//  The solver allows one missed blink, so the same state must be solved, with the hidden blink reported as missed.
class Test_RecordReplay : public UnitTest{
public:
    Test_RecordReplay(std::string record)
        : UnitTest("PokemonBDSP::BlinkRecovery - RecordReplay - " + record)
        , m_record(std::move(record))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record(m_record, record);
        if (!error.empty()){
            return error;
        }
        Replay full;
        error = replay_record(record, record.matches, full);
        for (size_t s = 0; error.empty() && s < full.streams.size(); s++){
            error = compare_events(full.streams[s], record.saved_blinks[s], 0.001);
            if (!error.empty()){
                error = record.labels[s] + ": " + error;
            }
        }
        if (error.empty() && std::abs(full.fit.period_seconds - record.period_seconds) > 1e-5){
            error = std::format(
                "Expected the tick {} the program fitted, got {}.",
                record.period_seconds, full.fit.period_seconds
            );
        }
        if (!error.empty()){
            return "With every blink shown: " + error;
        }

        //  The earliest blink is tick 0. Hiding it would renumber the state, so it stays.
        double earliest = full.streams[0][0].seconds;
        for (const std::vector<BlinkEvent>& stream : full.streams){
            earliest = std::min(earliest, stream[0].seconds);
        }

        size_t tried = 0;
        std::vector<std::string> failures;
        for (size_t eye = 0; eye < full.streams.size(); eye++){
            double resting = median_match(record.matches[eye]);
            for (size_t hidden = 0; hidden < full.streams[eye].size(); hidden++){
                const BlinkEvent& blink = full.streams[eye][hidden];
                if (blink.seconds == earliest){
                    continue;
                }
                tried++;
                std::string failure = try_hiding(record, full, eye, hidden, resting);
                if (!failure.empty()){
                    failures.emplace_back(std::format(
                        "{} blink at {:.2f}s: {}", record.labels[eye], blink.seconds, failure
                    ));
                }
            }
        }
        if (!failures.empty()){
            std::string message = std::format("{} of {} hidden blinks failed. ", failures.size(), tried);
            for (size_t c = 0; c < failures.size() && c < 5; c++){
                message += (c == 0 ? "" : " | ") + failures[c];
            }
            return message;
        }
        return true;
    }

private:
    //  Returns an error message, or "" if the hidden blink was handled correctly.
    static std::string try_hiding(
        const BlinkRecord& record, const Replay& full, size_t eye, size_t hidden, double resting
    ){
        //  Flatten the dip to the open-eye level.
        //  Blink times are moved 0.08 s before the middle of the dip,
        //  and a double blink's second dip comes 0.3 s after its first.
        double middle = full.streams[eye][hidden].seconds + 0.08;
        std::vector<std::vector<BlinkMatchSample>> matches = record.matches;
        for (BlinkMatchSample& sample : matches[eye]){
            double seconds = seconds_after(record.origin, sample);
            if (seconds > middle - 0.3 && seconds < middle + 0.6){
                sample.match = resting;
            }
        }

        Replay replay;
        std::string error = replay_record(record, matches, replay);
        if (!error.empty()){
            return error;
        }

        //  The other blinks are read as before.
        //  Flattening a dip moves the resting level a little,
        //  so their times may move a few milliseconds.
        std::vector<BlinkEvent> expected = full.streams[eye];
        expected.erase(expected.begin() + (ptrdiff_t)hidden);
        error = compare_events(replay.streams[eye], expected, 0.05);
        if (!error.empty()){
            return error;
        }

        //  The missed blink is the one shown before but not now.
        //  If it was the last blink, the samples now end before it, and nothing is missed.
        std::optional<uint64_t> missed;
        std::map<uint64_t, bool> now;
        for (const BlinkSample& sample : replay.samples){
            now[sample.advance] = sample.blinked;
        }
        for (const BlinkSample& sample : full.samples){
            auto iter = now.find(sample.advance);
            if (sample.blinked && iter != now.end() && !iter->second){
                missed = sample.advance;
            }
        }
        if (replay.solved.missed_blink_advance != missed){
            auto show = [](const std::optional<uint64_t>& advance){
                return advance.has_value() ? std::to_string(*advance) : std::string("none");
            };
            return "Expected the missed blink at advance " + show(missed)
                + ", got " + show(replay.solved.missed_blink_advance) + ".";
        }
        return "";
    }

    std::string m_record;
};


}   //  namespace



void add_tests_BlinkRecovery(UnitTestDatabase& database){
    database.add<Test_TooFewDips>();
    database.add<Test_LightAndCover>();
    database.add<Test_BuildSamples>();
    database.add<Test_NumberFromTickStart>();
    for (const char* record : RECORDS){
        database.add<Test_RecordReplay>(record);
    }
}



}
}
}
