/*  BDSP Blink Recovery Record
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <exception>
#include <sstream>
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Filesystem/FileIO.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP_StateSolver.h"
#include "PokemonBDSP_BlinkRecoveryRecord.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


std::string start_recovery_record(
    SingleSwitchProgramEnvironment& env,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers
){
    const GameSettings& settings = GameSettings::instance();
    if (!settings.save_blink_records() && !settings.save_blink_crops()){
        return "";
    }
    std::string folder = USER_FILE_PATH() + "/DebugDumps/BlinkRecovery/" + now_to_filestring() + "/";
    env.log_info("Saving blink recovery record to " + folder);
    VideoSnapshot scene = env.console.video().snapshot();
    if (scene){
        scene.frame->save(folder + "scene.png");
    }
    if (settings.save_blink_crops()){
        //  Set before the inference session starts, so the watchers never see it change.
        for (std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
            watcher->save_crops_to(folder + "crops/" + watcher->label() + "/");
        }
    }
    return folder;
}


static long long epoch_milliseconds(WallClock time){
    return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
}

//  Returns false if the file could not be written.
static bool save_text(const std::string& path, const std::string& text){
    FileIO file(path, FileMode::WRITE);
    return file.is_open() && file.write(text) == text.size() && file.flush();
}

void write_recovery_record(
    SingleSwitchProgramEnvironment& env,
    const std::string& folder,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    uint8_t humanoids,
    const RecoveryTrace& trace,
    const std::string& outcome,
    const std::string& reason,
    const std::string& state_kind,
    const Xorshift128State& state,
    const std::vector<uint8_t>& slots
){
    if (folder.empty()){
        return;
    }
    try{
        Filesystem::create_directories(Filesystem::Path(folder));
    }catch (const std::exception&){
        env.log_warning("Unable to create the blink recovery record folder: " + folder);
        return;
    }

    bool saved = true;
    for (const std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
        std::ostringstream file;
        file << "epoch_ms,match\n";
        for (const BlinkMatchSample& sample : watcher->samples()){
            file << epoch_milliseconds(sample.timestamp) << "," << tostr_fixed(sample.match, 5) << "\n";
        }
        saved &= save_text(folder + watcher->label() + ".csv", file.str());
    }

    {
        std::ostringstream file;
        file << "stream,label,seconds,type\n";
        for (size_t s = 0; s < trace.streams.size() && s < watchers.size(); s++){
            for (const BlinkEvent& event : trace.streams[s]){
                file << s << "," << watchers[s]->label() << "," << tostr_fixed(event.seconds, 4)
                    << "," << blink_type_name(event.type) << "\n";
            }
        }
        saved &= save_text(folder + "streams.csv", file.str());
    }

    {
        std::ostringstream file;
        file << "outcome=" << outcome << "\n";
        file << "reason=" << reason << "\n";
        file << "humanoids=" << (int)humanoids << "\n";
        file << "period_seconds=" << tostr_fixed(trace.period_seconds, 6) << "\n";
        file << "origin_epoch_ms="
            << (trace.origin == WallClock::min() ? 0 : epoch_milliseconds(trace.origin)) << "\n";
        std::string labels;
        std::string boxes;
        for (const std::unique_ptr<EyeBlinkWatcher>& watcher : watchers){
            const ImageFloatBox& box = watcher->search_box();
            labels += (labels.empty() ? "" : ",") + watcher->label();
            boxes += (boxes.empty() ? "" : ";") + watcher->label() + ":"
                + tostr_fixed(box.x, 4) + "," + tostr_fixed(box.y, 4) + ","
                + tostr_fixed(box.width, 4) + "," + tostr_fixed(box.height, 4);
        }
        file << "labels=" << labels << "\n";
        file << "search_boxes=" << boxes << "\n";
        std::string thresholds;
        for (double threshold : trace.thresholds){
            thresholds += (thresholds.empty() ? "" : ",") + tostr_fixed(threshold, 5);
        }
        file << "thresholds=" << thresholds << "\n";
        std::string slot_list;
        for (uint8_t slot : slots){
            slot_list += (slot_list.empty() ? "" : ",") + std::to_string(slot);
        }
        file << "slots=" << slot_list << "\n";
        file << "state_kind=" << state_kind << "\n";
        file << "state=" << tostr_hex_padded(8, state.s0) << "," << tostr_hex_padded(8, state.s1)
            << "," << tostr_hex_padded(8, state.s2) << "," << tostr_hex_padded(8, state.s3) << "\n";
        saved &= save_text(folder + "summary.txt", file.str());
    }
    if (!saved){
        env.log_warning("Unable to write all of the blink recovery record to " + folder);
        return;
    }
    env.log_info("Saved blink recovery record to " + folder);
}


std::string describe_disagreements(
    const Xorshift128State& state,
    const std::vector<std::vector<BlinkEvent>>& streams,
    const std::vector<uint8_t>& slots,
    uint8_t humanoids,
    double period_seconds,
    const std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers
){
    if (slots.empty() || slots.size() != streams.size() || humanoids == 0){
        return "no slot layout to compare against";
    }
    std::vector<BlinkSample> samples;
    std::string failure;
    if (!build_samples(streams, slots, humanoids, period_seconds, samples, failure)){
        return "could not lay the blinks out: " + failure;
    }
    uint8_t lowest = *std::min_element(slots.begin(), slots.end());
    double earliest = streams[0].empty() ? 0 : streams[0][0].seconds;
    for (const std::vector<BlinkEvent>& stream : streams){
        if (!stream.empty()){
            earliest = std::min(earliest, stream[0].seconds);
        }
    }

    const size_t SHOWN = 8;
    size_t count = 0;
    std::string detail;
    Xorshift128 rng(state);
    uint64_t at = 0;
    for (const BlinkSample& sample : samples){
        while (at < sample.advance){
            rng.next();
            at++;
        }
        uint32_t roll = rng.next();
        at++;

        bool predicted = humanoid_blinks(roll);
        BlinkType predicted_type = humanoid_blink_type(roll);
        bool wrong_type = predicted && sample.blinked
            && sample.type.has_value() && *sample.type != predicted_type;
        if (predicted == sample.blinked && !wrong_type){
            continue;
        }
        count++;
        if (count > SHOWN){
            continue;
        }

        uint64_t absolute = sample.advance + lowest;
        uint8_t slot = (uint8_t)(absolute % humanoids);
        uint64_t tick = absolute / humanoids;
        std::string who = "slot " + std::to_string(slot);
        for (size_t c = 0; c < slots.size() && c < watchers.size(); c++){
            if (slots[c] == slot){
                who = watchers[c]->label();
            }
        }
        std::string seen = sample.type.has_value()
            ? std::string(blink_type_name(*sample.type)) : std::string("blink");
        std::string what;
        if (!sample.blinked){
            what = "predicted " + std::string(blink_type_name(predicted_type)) + ", saw none";
        }else if (!predicted){
            what = "saw " + seen + ", predicted none";
        }else{
            what = "saw " + seen + ", predicted " + blink_type_name(predicted_type);
        }
        detail += (detail.empty() ? "" : "; ") + who + " tick " + std::to_string(tick)
            + " (~" + tostr_fixed(earliest + (double)tick * period_seconds, 1) + "s): " + what;
    }
    if (count == 0){
        return "no disagreements";
    }
    return std::to_string(count) + " disagreement(s): " + detail + (count > SHOWN ? "; ..." : "");
}


}
}
}
