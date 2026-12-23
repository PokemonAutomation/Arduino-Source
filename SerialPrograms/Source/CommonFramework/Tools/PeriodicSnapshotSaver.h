/*  Periodic Snapshot Saver
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Save the screen to a folder at a fixed rate, in the background.
 *
 */

#ifndef PokemonAutomation_PeriodicSnapshotSaver_H
#define PokemonAutomation_PeriodicSnapshotSaver_H

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <string>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Concurrency/AsyncTask.h"

namespace PokemonAutomation{

class Logger;
class VideoFeed;
struct VideoSnapshot;
class UnitTestDatabase;


//
//  Saves from construction until either destruction or the cancellation of the parent scope.
//  The destructor waits for the snapshots that are still being saved.
//
//  The files are named after the time of the snapshot: `folder`/<now_to_filestring()><extension>
//
//  Images are encoded in parallel. If that still can't keep up with the period, snapshots are
//  skipped. The destructor logs how many.
//
class PeriodicSnapshotSaver{
public:
    struct Settings{
        std::chrono::milliseconds period;
        //  Image format, with the dot. Use ".png" if the images need to be lossless.
        std::string extension;
    };

    //  `folder` must end with a "/". It is created if it doesn't exist.
    //  `settings` is called before each snapshot, so they can change at any time. It is called
    //  from another thread.
    PeriodicSnapshotSaver(
        Logger& logger, VideoFeed& video, CancellableScope& parent,
        std::string folder, std::function<Settings()> settings
    );
    ~PeriodicSnapshotSaver();

private:
    void capture_loop();
    void save(const VideoSnapshot& snapshot, const std::string& extension);

private:
    Logger& m_logger;
    VideoFeed& m_video;
    const std::string m_folder;
    const std::function<Settings()> m_settings;
    CancellableHolder<CancellableScope> m_scope;

    std::atomic<size_t> m_saved;

    //  Only the capture task uses these while it runs.
    size_t m_skipped = 0;
    std::deque<AsyncTask> m_pending;

    AsyncTask m_capture_task;
};


void add_tests_PeriodicSnapshotSaver(UnitTestDatabase& database);


}
#endif
