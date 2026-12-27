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
#include "PokemonBDSP_PokemonBlinkRecovery.h"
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

//  Records where a Pokemon blinks too, with its eye not watched.
//  Their summary.txt also has the "pokemon" count, the "search_min" and "search_max" it was placed in,
//  and "first_advance", where tick 0 was placed.
//  Where a Pokemon was caught afterward, "landed" is the advance it was made on, after a press on "press_tick".
//  Otherwise the placement was confirmed by every later blink fitting it.
const char* const SCENE_RECORDS[] = {
    "Azelf_Player_Pokemon",
    "Azelf_Player_Pokemon_Swap",
};

//  Records with a interact with the Pokemon, which added rolls the blinks after it settle.
//  Their summary.txt also has "extra_rolls" with the interaction's tick, "unwatched_epoch_ms" for the time it took,
//  and "tick_zero_epoch_ms" and "tick_seconds" as the program last fitted them.
//  "interact_rolls" is the count the blinks fit, and "settled_ticks" the ticks watched when the program first settled it.
//  These were saved when 1.5 s after the interaction was left out, so the test leaves out the 1 s more itself.
const char* const INTERACT_RECORDS[] = {
    "Uxie_Player_Pokemon_Interact",
};

//  Records where the Pokemon's own eye is watched after the interaction, since the player's can't be seen then.
//  "Pokemon.csv" has its match scores, and summary.txt has the same lines as for the interactions above.
const char* const WATCHED_RECORDS[] = {
    "Mesprit_Player_Pokemon_Watched",
    "Mesprit_Player_Pokemon_Watched_Caught",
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
    std::map<std::string, std::string> summary;             //  every line of summary.txt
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
    //  A watched Pokemon has no slot, since only humanoids take turns to blink.
    size_t slots = record.labels.size() - std::count(record.labels.begin(), record.labels.end(), "Pokemon");
    if (record.labels.empty() || record.thresholds.size() != record.labels.size()
        || record.slots.size() != slots || words.size() != 4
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
    record.summary = std::move(summary);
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


//  Where a Pokemon blinks too.

//  A number from the record's summary.txt, or -1 if it has none.
int64_t summary_number(const BlinkRecord& record, const std::string& key){
    auto iter = record.summary.find(key);
    return iter == record.summary.end() ? -1 : std::stoll(iter->second);
}

//  The search the program makes from a record's match scores, with the first "max_blinks" blinks.
//  Returns an error message, or "" if the request was made.
std::string pokemon_request(const BlinkRecord& record, size_t max_blinks, PokemonReidentifyRequest& request){
    if (summary_number(record, "pokemon") < 1 || summary_number(record, "search_min") < 0
        || summary_number(record, "search_max") < 0 || summary_number(record, "first_advance") < 0
    ){
        return "The record's summary.txt has no blinking Pokemon.";
    }
    std::vector<std::vector<BlinkEvent>> streams =
        build_blink_streams(record.matches, record.thresholds, record.origin);
    if (streams.empty() || streams[0].empty()){
        return "No blinks were read.";
    }
    for (std::vector<BlinkEvent>& stream : streams){
        if (stream.size() > max_blinks){
            stream.resize(max_blinks);
        }
    }
    TickFit fit = fit_tick_period(streams[0]);
    if (!(fit.period_seconds > 0)){
        return "The tick length could not be fitted.";
    }
    WallClock tick_zero = record.origin + std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(fit_tick_zero(streams, fit.period_seconds))
    );

    request = PokemonReidentifyRequest();
    request.base_state = record.state;
    request.search_min = (uint64_t)summary_number(record, "search_min");
    request.search_max = (uint64_t)summary_number(record, "search_max");
    request.model.humanoids = record.humanoids;
    request.model.pokemon = (uint8_t)summary_number(record, "pokemon");
    request.model.tick_seconds = fit.period_seconds;
    if (!pokemon_blink_eyes(
        streams, record.slots, record.origin, tick_zero, fit.period_seconds, request.eyes, request.ticks
    )){
        return "Two blinks were read on one tick.";
    }
    return "";
}

//  "" if the search placed tick 0 where the record says, alone.
std::string check_placed(const BlinkRecord& record, const PokemonReidentifyResult& result){
    //  Starts next to each other that can't be told apart may all be kept.
    //  A record gives them as "first_advance" up to "first_advance_max".
    uint64_t expected = (uint64_t)summary_number(record, "first_advance");
    int64_t expected_max = summary_number(record, "first_advance_max");
    uint64_t highest = expected_max < 0 ? expected : (uint64_t)expected_max;
    if (!result.success){
        return "Not placed: " + result.failure_reason;
    }
    for (const PokemonBlinkGuess& guess : result.guesses){
        if (guess.first_advance < expected || guess.first_advance > highest){
            return std::format("Placed at {}, expected {} to {}.", guess.first_advance, expected, highest);
        }
    }
    return "";
}


//  The state is placed where it was confirmed,
//  with every blink and with the few the program placed it from.
class Test_PokemonPlace : public UnitTest{
public:
    Test_PokemonPlace(std::string record)
        : UnitTest("PokemonBDSP::PokemonStateReidentifier - Place - " + record)
        , m_record(std::move(record))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record(m_record, record);
        if (!error.empty()){
            return error;
        }
        for (size_t blinks : {(size_t)6, SIZE_MAX}){
            PokemonReidentifyRequest request;
            error = pokemon_request(record, blinks, request);
            if (error.empty()){
                error = check_placed(record, reidentify_advances_with_pokemon(request));
            }
            if (!error.empty()){
                return (blinks == SIZE_MAX ? "With every blink: " : std::format("With {} blinks: ", blinks)) + error;
            }
        }
        return true;
    }

private:
    std::string m_record;
};


//  A missed blink may stop the state from being placed, but must never place it somewhere else.
class Test_PokemonMissedBlink : public UnitTest{
public:
    Test_PokemonMissedBlink(std::string record)
        : UnitTest("PokemonBDSP::PokemonStateReidentifier - MissedBlink - " + record)
        , m_record(std::move(record))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record(m_record, record);
        if (!error.empty()){
            return error;
        }
        PokemonReidentifyRequest full;
        error = pokemon_request(record, SIZE_MAX, full);
        if (!error.empty()){
            return error;
        }

        //  The earliest blink is tick 0. Dropping it would renumber the ticks, so it stays.
        std::vector<std::string> failures;
        for (size_t eye = 0; eye < full.eyes.size(); eye++){
            for (size_t hidden = 1; hidden < full.eyes[eye].blink_ticks.size(); hidden++){
                PokemonReidentifyRequest request = full;
                std::vector<uint64_t>& ticks = request.eyes[eye].blink_ticks;
                uint64_t tick = ticks[hidden];
                ticks.erase(ticks.begin() + (ptrdiff_t)hidden);
                PokemonReidentifyResult result = reidentify_advances_with_pokemon(request);
                if (result.success){
                    error = check_placed(record, result);
                    if (!error.empty()){
                        failures.emplace_back(std::format("blink on tick {} missed: {}", tick, error));
                    }
                }
            }
        }
        if (!failures.empty()){
            std::string message;
            for (const std::string& failure : failures){
                message += (message.empty() ? "" : " | ") + failure;
            }
            return message;
        }
        return true;
    }

private:
    std::string m_record;
};


//  The Pokemon caught afterward was made a fixed time after the press, about 10.3 s.
//  The moment its rolls were taken is found within the times the guesses allow for that.
class Test_PokemonMoment : public UnitTest{
public:
    Test_PokemonMoment(std::string record)
        : UnitTest("PokemonBDSP::PokemonStateReidentifier - Moment - " + record)
        , m_record(std::move(record))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        const uint64_t START_ADVANCES = 85;

        BlinkRecord record;
        std::string error = load_blink_record(m_record, record);
        if (!error.empty()){
            return error;
        }
        int64_t press_tick = summary_number(record, "press_tick");
        int64_t landed = summary_number(record, "landed");
        if (press_tick < 0 || landed < (int64_t)START_ADVANCES){
            //  Nothing was caught after this record, so there is nothing to check.
            return true;
        }
        PokemonReidentifyRequest request;
        error = pokemon_request(record, SIZE_MAX, request);
        if (!error.empty()){
            return error;
        }
        PokemonReidentifyResult placed = reidentify_advances_with_pokemon(request);
        error = check_placed(record, placed);
        if (!error.empty()){
            return error;
        }

        //  When the press was sent, as the program times it.
        double tick_seconds = request.model.tick_seconds;
        double pressed = (double)press_tick * tick_seconds + BDSP_PRESS_DELAY_SECONDS - tick_seconds / 2;

        PokemonBlinkMoment moment;
        if (!pick_pokemon_blink_moment(
            request.base_state, request.model, placed.guesses, (uint64_t)landed - START_ADVANCES,
            pressed, pressed + 30, moment
        )){
            return "Too many guesses to follow.";
        }
        if (!moment.found){
            return "No moment found.";
        }
        double after = moment.seconds - pressed;
        if (after < 9.2 || after > 10.45){
            return std::format("The moment is {:.2f}s after the press, expected about 10.3s.", after);
        }
        return true;
    }

private:
    std::string m_record;
};


//  The interaction's rolls are found from the blinks after it, as the program follows the state:
//  the blinks during the interaction are left out, those after it are moved by their average offset from the ticks,
//  and each count is tried alone.
class Test_PokemonInteract : public UnitTest{
public:
    Test_PokemonInteract(std::string record)
        : UnitTest("PokemonBDSP::PokemonStateReidentifier - Interact - " + record)
        , m_record(std::move(record))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record(m_record, record);
        if (!error.empty()){
            return error;
        }
        std::vector<std::string> interaction = split_fields(record.summary["extra_rolls"], ':');
        std::vector<std::string> span = split_fields(record.summary["unwatched_epoch_ms"], '-');
        int64_t expected = summary_number(record, "interact_rolls");
        if (interaction.size() < 1 || span.size() != 2 || expected < 0 || summary_number(record, "tick_zero_epoch_ms") < 0){
            return "The record's summary.txt has no interaction.";
        }
        uint64_t interact_tick = std::stoull(interaction[0]);
        double tick_seconds = std::stod(record.summary["tick_seconds"]);
        WallClock tick_zero(std::chrono::milliseconds(summary_number(record, "tick_zero_epoch_ms")));
        WallClock began(std::chrono::milliseconds(std::stoll(span[0])));
        WallClock ended(std::chrono::milliseconds(std::stoll(span[1])));
        double zero_seconds = std::chrono::duration<double>(tick_zero - record.origin).count();
        double began_seconds = std::chrono::duration<double>(began - record.origin).count();
        double ended_seconds = std::chrono::duration<double>(ended - record.origin).count() + 1.0;

        //  The blinks the program read, without those during the interaction.
        std::vector<BlinkEvent> blinks;
        for (const BlinkEvent& event : record.saved_blinks[0]){
            if (event.seconds < began_seconds || event.seconds > ended_seconds){
                blinks.emplace_back(event);
            }
        }

        std::string message;
        int64_t settled_ticks = summary_number(record, "settled_ticks");
        for (int64_t up_to : {settled_ticks, (int64_t)-1}){
            std::vector<BlinkEvent> used;
            for (const BlinkEvent& event : blinks){
                double tick = (event.seconds - zero_seconds) / tick_seconds;
                if (up_to < 0 || std::llround(tick) < up_to){
                    used.emplace_back(event);
                }
            }
            //  The blinks after the interaction are moved by their average offset from the ticks.
            double total = 0;
            size_t after = 0;
            for (const BlinkEvent& event : used){
                if (event.seconds > ended_seconds){
                    double offset = event.seconds - zero_seconds;
                    total += offset - std::round(offset / tick_seconds) * tick_seconds;
                    after++;
                }
            }
            double shift = after == 0 ? 0 : total / (double)after;
            for (BlinkEvent& event : used){
                if (event.seconds > ended_seconds){
                    event.seconds -= shift;
                }
            }

            PokemonReidentifyRequest request;
            request.base_state = record.state;
            request.search_min = (uint64_t)summary_number(record, "first_advance");
            request.search_max = request.search_min;
            request.model.humanoids = record.humanoids;
            request.model.pokemon = (uint8_t)summary_number(record, "pokemon");
            request.model.tick_seconds = tick_seconds;
            if (!pokemon_blink_eyes({used}, record.slots, record.origin, tick_zero, tick_seconds, request.eyes, request.ticks)){
                return "Two blinks were read on one tick.";
            }
            //  The ticks within half a tick of the interaction were not watched, as the program counts them.
            PokemonBlinkUnwatched unwatched;
            unwatched.first = (uint64_t)std::ceil(std::max((began_seconds - zero_seconds) / tick_seconds - 0.5, 0.0));
            unwatched.last = std::min<uint64_t>(
                (uint64_t)std::floor((ended_seconds - zero_seconds) / tick_seconds + 0.5), request.ticks - 1
            );
            request.unwatched.emplace_back(unwatched);

            std::string fits;
            bool expected_fits = false;
            for (uint32_t rolls = 0; rolls <= 16; rolls++){
                PokemonReidentifyRequest other = request;
                other.model.extra_rolls.push_back({interact_tick, rolls, rolls, 0});
                if (reidentify_advances_with_pokemon(other).success){
                    fits += (fits.empty() ? "" : ", ") + std::to_string(rolls);
                    expected_fits |= rolls == (uint32_t)expected;
                }
            }
            if (!expected_fits){
                message += std::format(
                    "{}With ticks up to {} (blinks after the interaction moved {:.3f}s): {} did not fit, {} did. ",
                    message.empty() ? "" : "| ", request.ticks, shift, expected, fits.empty() ? "none" : fits
                );
            }
        }
        if (!message.empty()){
            return message;
        }
        return true;
    }

private:
    std::string m_record;
};


//  The interaction's rolls are found from the Pokemon's own blinks after it.
//  Only one count may fit them.
//  A missed blink may stop every count from fitting, but must never make a wrong one fit.
class Test_PokemonWatched : public UnitTest{
public:
    Test_PokemonWatched(std::string record)
        : UnitTest("PokemonBDSP::PokemonStateReidentifier - Watched - " + record)
        , m_record(std::move(record))
    {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        BlinkRecord record;
        std::string error = load_blink_record(m_record, record);
        if (!error.empty()){
            return error;
        }
        std::vector<std::string> interaction = split_fields(record.summary["extra_rolls"], ':');
        std::vector<std::string> span = split_fields(record.summary["unwatched_epoch_ms"], '-');
        int64_t expected = summary_number(record, "interact_rolls");
        if (record.labels.size() != 2 || interaction.empty() || span.empty() || expected < 0
            || summary_number(record, "first_advance") < 0 || summary_number(record, "tick_zero_epoch_ms") < 0
        ){
            return "The record's summary.txt has no interaction with a watched Pokemon.";
        }

        //  Both eyes' blinks are read again from their match scores.
        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(record.matches, record.thresholds, record.origin);
        for (size_t s = 0; s < streams.size(); s++){
            error = compare_events(streams[s], record.saved_blinks[s], 0.001);
            if (!error.empty()){
                return record.labels[s] + ": " + error;
            }
        }

        uint64_t interact_tick = std::stoull(interaction[0]);
        double tick_seconds = std::stod(record.summary["tick_seconds"]);
        WallClock tick_zero(std::chrono::milliseconds(summary_number(record, "tick_zero_epoch_ms")));
        WallClock began(std::chrono::milliseconds(std::stoll(span[0])));
        auto after_tick_zero = [&](WallClock time){
            return std::chrono::duration<double>(time - tick_zero).count();
        };

        PokemonReidentifyRequest request;
        request.base_state = record.state;
        request.search_min = (uint64_t)summary_number(record, "first_advance");
        request.search_max = request.search_min;
        request.model.humanoids = record.humanoids;
        request.model.pokemon = (uint8_t)summary_number(record, "pokemon");
        request.model.tick_seconds = tick_seconds;
        //  As the program sets it once the player's eye can't be seen.
        request.model.edge_seconds = 0.15;
        if (!pokemon_blink_eyes(
            {streams[0]}, {record.slots[0]}, record.origin, tick_zero, tick_seconds, request.eyes, request.ticks
        )){
            return "Two blinks were read on one tick.";
        }

        //  The program counts the Pokemon's blinks from 300ms after it starts watching,
        //  up to 800ms ago, since a later one may still change.
        double zero_seconds = std::chrono::duration<double>(tick_zero - record.origin).count();
        request.pokemon_watch.watched = true;
        request.pokemon_watch.from = after_tick_zero(record.matches[1].front().timestamp) + 0.3;
        request.pokemon_watch.to = after_tick_zero(record.matches[1].back().timestamp) - 0.8;
        for (const BlinkEvent& event : streams[1]){
            request.pokemon_watch.blinks.emplace_back(event.seconds - zero_seconds);
        }
        request.ticks = std::max(request.ticks, (uint64_t)(request.pokemon_watch.to / tick_seconds) + 1);

        //  The player's eye is not watched from the interaction on.
        PokemonBlinkUnwatched unwatched;
        unwatched.first = (uint64_t)std::ceil(std::max(after_tick_zero(began) / tick_seconds - 0.5, 0.0));
        unwatched.last = request.ticks - 1;
        request.unwatched.emplace_back(unwatched);

        const std::vector<uint32_t> right{(uint32_t)expected};
        std::vector<uint32_t> fits = counts_that_fit(request, interact_tick);
        if (fits != right){
            return std::format("Expected only {} roll(s) to fit, but {} did.", expected, show(fits));
        }

        for (size_t hidden = 0; hidden < request.pokemon_watch.blinks.size(); hidden++){
            PokemonReidentifyRequest missed = request;
            std::vector<double>& blinks = missed.pokemon_watch.blinks;
            blinks.erase(blinks.begin() + (ptrdiff_t)hidden);
            fits = counts_that_fit(missed, interact_tick);
            if (!fits.empty() && fits != right){
                return std::format("With Pokemon blink {} missed, {} roll(s) fit.", hidden + 1, show(fits));
            }
        }
        return true;
    }

private:
    //  The counts that fit when each is tried alone.
    static std::vector<uint32_t> counts_that_fit(const PokemonReidentifyRequest& request, uint64_t interact_tick){
        std::vector<uint32_t> ret;
        for (uint32_t rolls = 0; rolls <= 16; rolls++){
            PokemonReidentifyRequest alone = request;
            alone.model.extra_rolls.push_back({interact_tick, rolls, rolls, 0});
            if (reidentify_advances_with_pokemon(alone).success){
                ret.emplace_back(rolls);
            }
        }
        return ret;
    }
    static std::string show(const std::vector<uint32_t>& counts){
        std::string ret;
        for (uint32_t count : counts){
            ret += (ret.empty() ? "" : ", ") + std::to_string(count);
        }
        return ret.empty() ? "none" : ret;
    }

    std::string m_record;
};


}   //  namespace



void add_tests_BlinkRecovery(UnitTestDatabase& database){
    database.add<Test_TooFewDips>();
    database.add<Test_LightAndCover>();
    database.add<Test_BuildSamples>();
    for (const char* record : RECORDS){
        database.add<Test_RecordReplay>(record);
    }
    for (const char* record : SCENE_RECORDS){
        database.add<Test_PokemonPlace>(record);
        database.add<Test_PokemonMissedBlink>(record);
        database.add<Test_PokemonMoment>(record);
    }
    for (const char* record : INTERACT_RECORDS){
        database.add<Test_PokemonInteract>(record);
    }
    for (const char* record : WATCHED_RECORDS){
        database.add<Test_PokemonWatched>(record);
    }
}



}
}
}
