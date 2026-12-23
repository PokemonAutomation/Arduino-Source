/*  Periodic Snapshot Saver
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <format>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Common/Cpp/Time.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "GlobalThreadPools.h"
#include "PeriodicSnapshotSaver.h"

namespace PokemonAutomation{

namespace{

//  A 1080p snapshot is 8 MB until it is saved. So this is about 256 MB.
constexpr size_t MAX_PENDING_SNAPSHOTS = 32;

//  Don't spin if the period is zero.
constexpr std::chrono::milliseconds MIN_PERIOD(1);

}


PeriodicSnapshotSaver::PeriodicSnapshotSaver(
    Logger& logger, VideoFeed& video, CancellableScope& parent,
    std::string folder, std::function<Settings()> settings
)
    : m_logger(logger)
    , m_video(video)
    , m_folder(std::move(folder))
    , m_settings(std::move(settings))
    , m_scope(parent)
    , m_saved(0)
{
    m_logger.log("Saving snapshots to: " + m_folder);
    m_capture_task = GlobalThreadPools::unlimited_normal().dispatch_now_blocking([this]{
        try{
            capture_loop();
        }catch (OperationCancelledException&){
        }catch (Exception& e){
            m_logger.log("Stopped saving snapshots: " + e.to_str(), COLOR_RED);
        }catch (std::exception& e){
            m_logger.log(std::string("Stopped saving snapshots: ") + e.what(), COLOR_RED);
        }
    });
}
PeriodicSnapshotSaver::~PeriodicSnapshotSaver(){
    m_scope.cancel(nullptr);
    m_capture_task.wait_and_ignore_exceptions();
    m_pending.clear();
    m_logger.log(std::format(
        "Snapshots: {} saved, {} skipped because saving is too slow.",
        m_saved.load(), m_skipped
    ));
}

void PeriodicSnapshotSaver::capture_loop(){
    WallClock next = current_time();
    WallClock last_timestamp = WallClock::min();
    while (true){
        m_scope.throw_if_cancelled();
        const Settings settings = m_settings();

        const VideoSnapshot snapshot = m_video.snapshot();
        if (snapshot && snapshot.timestamp != last_timestamp){
            last_timestamp = snapshot.timestamp;
            save(snapshot, settings.extension);
        }

        //  Don't try to catch up if this is late.
        next = std::max(next + std::max(settings.period, MIN_PERIOD), current_time());
        m_scope.wait_until(next);
    }
}

void PeriodicSnapshotSaver::save(const VideoSnapshot& snapshot, const std::string& extension){
    while (!m_pending.empty() && m_pending.front().is_finished()){
        m_pending.pop_front();
    }
    if (m_pending.size() >= MAX_PENDING_SNAPSHOTS){
        m_skipped++;
        return;
    }
    m_pending.emplace_back(GlobalThreadPools::computation_normal().dispatch(
        [this, frame = snapshot.frame, path = m_folder + now_to_filestring() + extension]{
            if (frame->save(path)){
                m_saved++;
            }
        }
    ));
}



namespace{

//  Every frame has a different color. After `frames`, the video is frozen on the last one.
class TestVideoFeed : public VideoFeed{
public:
    TestVideoFeed(size_t frames)
        : m_frames(frames)
        , m_start(current_time())
        , m_calls(0)
    {}

    size_t calls() const{ return m_calls; }

    static uint32_t color(size_t frame){
        return 0xff102030 + (uint32_t)frame;
    }

    virtual void add_frame_listener(VideoFrameListener&) override{}
    virtual void remove_frame_listener(VideoFrameListener&) override{}
    virtual void reset() override{}
    virtual VideoSnapshot snapshot_latest_blocking() override{
        const size_t frame = std::min(m_calls++, m_frames - 1);
        ImageRGB32 image(64, 36);
        image.fill(color(frame));
        return VideoSnapshot(std::move(image), m_start + std::chrono::milliseconds(frame));
    }
    virtual VideoSnapshot snapshot_recent_nonblocking(WallClock) override{
        return snapshot_latest_blocking();
    }
    virtual double fps_source() const override{ return 0; }
    virtual double fps_display() const override{ return 0; }

private:
    const size_t m_frames;
    const WallClock m_start;
    std::atomic<size_t> m_calls;
};


//  Each frame is saved once, in order and without any loss.
class Test_PeriodicSnapshotSaver : public UnitTest{
public:
    Test_PeriodicSnapshotSaver()
        : UnitTest("CommonFramework::PeriodicSnapshotSaver")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t FRAMES = 10;

        const std::string folder = UNIT_TEST_DEBUG_PATH() + "PeriodicSnapshotSaver/" + now_to_filestring() + "/";
        TestVideoFeed video(FRAMES);
        {
            PeriodicSnapshotSaver saver(
                logger, video, scope, folder,
                []{ return PeriodicSnapshotSaver::Settings{std::chrono::milliseconds(10), ".png"}; }
            );
            const WallClock deadline = current_time() + std::chrono::seconds(30);
            while (video.calls() < FRAMES + 5){
                if (current_time() > deadline){
                    return "The snapshots are too slow.";
                }
                scope.wait_for(std::chrono::milliseconds(10));
            }
        }

        std::vector<std::string> files;
        for (const Filesystem::Path& path : Filesystem::list_directory(Filesystem::Path(folder))){
            files.emplace_back(path.string());
        }
        std::sort(files.begin(), files.end());
        if (files.size() != FRAMES){
            return std::format("Expected {} files, found {}.", FRAMES, files.size());
        }
        for (size_t c = 0; c < FRAMES; c++){
            const ImageRGB32 image(files[c]);
            if (image.width() != 64 || image.height() != 36 || image.pixel(5, 5) != TestVideoFeed::color(c)){
                return "Wrong image: " + files[c];
            }
        }

        Filesystem::remove_all(Filesystem::Path(folder));
        return true;
    }
};

}

void add_tests_PeriodicSnapshotSaver(UnitTestDatabase& database){
    database.add<Test_PeriodicSnapshotSaver>();
}



}
