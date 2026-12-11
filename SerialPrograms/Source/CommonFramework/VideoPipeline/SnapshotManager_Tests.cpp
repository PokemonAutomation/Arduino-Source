/*  Snapshot Manager Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <atomic>
#include <chrono>
#include <format>
#include <memory>
#include <string>
#include <thread>
#include <mutex>
#include "Common/Cpp/Time.h"
#include "Common/Cpp/Concurrency/ConditionVariable.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "SnapshotManager.h"
#include "SnapshotManager_Tests.h"

namespace PokemonAutomation{
namespace{


constexpr size_t WIDTH = 4;
constexpr size_t HEIGHT = 2;


//  Blocks the conversions of the frames that use it while it is closed.
class Gate{
public:
    void close(){
        std::lock_guard<Mutex> lg(m_lock);
        m_open = false;
    }
    void open(){
        {
            std::lock_guard<Mutex> lg(m_lock);
            m_open = true;
        }
        m_cv.notify_all();
    }
    void wait() const{
        std::unique_lock<Mutex> lg(m_lock);
        m_cv.wait(lg, [this]{ return m_open; });
    }

private:
    mutable Mutex m_lock;
    mutable ConditionVariable m_cv;
    bool m_open = true;
};

//  Opens the gate when it goes out of scope, so that a failed test can't leave
//  a conversion blocked.
class GateOpener{
public:
    GateOpener(Gate& gate)
        : m_gate(gate)
    {}
    ~GateOpener(){
        m_gate.open();
    }

private:
    Gate& m_gate;
};

//  A frame of one color that counts its conversions.
class SolidFrame : public VideoFrame{
public:
    SolidFrame(WallClock timestamp, uint32_t color, std::atomic<size_t>* conversions = nullptr, const Gate* gate = nullptr)
        : VideoFrame(timestamp)
        , m_color(color)
        , m_conversions(conversions)
        , m_gate(gate)
    {}
    //  The "force_full_range" of the last conversion.
    mutable std::atomic<bool> force_full_range{false};

    virtual ImageRGB32 to_ImageRGB32(bool p_force_full_range) const override{
        force_full_range = p_force_full_range;
        if (m_conversions != nullptr){
            (*m_conversions)++;
        }
        if (m_gate != nullptr){
            m_gate->wait();
        }
        ImageRGB32 image(WIDTH, HEIGHT);
        image.fill(m_color);
        return image;
    }
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const override{
        return nullptr;
    }

private:
    uint32_t m_color;
    std::atomic<size_t>* m_conversions;
    const Gate* m_gate;
};

bool force_full_range(){
    return false;
}

bool is_color(const VideoSnapshot& snapshot, uint32_t color){
    if (!snapshot || snapshot->width() != WIDTH || snapshot->height() != HEIGHT){
        return false;
    }
    for (size_t y = 0; y < HEIGHT; y++){
        for (size_t x = 0; x < WIDTH; x++){
            if (snapshot->pixel(x, y) != color){
                return false;
            }
        }
    }
    return true;
}

//  The conversion runs on a thread pool. Return the first snapshot that is valid.
VideoSnapshot wait_for_snapshot(SnapshotManager& manager, WallClock min_time){
    WallClock deadline = current_time() + std::chrono::seconds(10);
    while (current_time() < deadline){
        VideoSnapshot snapshot = manager.snapshot_recent_nonblocking(min_time);
        if (snapshot){
            return snapshot;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return VideoSnapshot();
}


UnitTestResult test_cache(Logger& logger){
    VideoFrameCache cache(logger);

    std::shared_ptr<const VideoFrame> frame;
    WallClock timestamp = current_time();
    if (cache.seqnum() != 0 || cache.get_latest(frame, timestamp) != 0 || frame || timestamp != WallClock::min()){
        return std::string("A new cache isn't empty.");
    }

    WallClock time0 = current_time();
    auto frame0 = std::make_shared<SolidFrame>(time0, 0xff112233);
    cache.push_frame(frame0);
    if (cache.seqnum() != 1){
        return std::format("Expected sequence number 1, got {}.", cache.seqnum());
    }

    WallClock time1 = time0 + std::chrono::milliseconds(5);
    auto frame1 = std::make_shared<SolidFrame>(time1, 0xff445566);
    cache.push_frame(frame1);
    uint64_t seqnum = cache.get_latest(frame, timestamp);
    if (seqnum != 2){
        return std::format("Expected sequence number 2, got {}.", seqnum);
    }
    if (frame != frame1 || timestamp != time1){
        return std::string("Didn't return the latest frame and its timestamp.");
    }
    return true;
}

UnitTestResult test_empty(Logger& logger){
    VideoFrameCache cache(logger);
    SnapshotManager manager(logger, cache, &force_full_range);

    VideoSnapshot snapshot = manager.snapshot_latest_blocking();
    if (snapshot || snapshot.timestamp != WallClock::min()){
        return std::string("An empty cache returned a snapshot.");
    }
    return true;
}

UnitTestResult test_blocking(Logger& logger){
    VideoFrameCache cache(logger);
    std::atomic<bool> full_range(true);
    SnapshotManager manager(logger, cache, [&]{ return full_range.load(); });
    std::atomic<size_t> conversions(0);

    WallClock time0 = current_time();
    auto frame0 = std::make_shared<SolidFrame>(time0, 0xff112233, &conversions);
    cache.push_frame(frame0);

    VideoSnapshot snapshot = manager.snapshot_latest_blocking();
    if (!is_color(snapshot, 0xff112233)){
        return std::string("Wrong snapshot pixels.");
    }
    if (snapshot.timestamp != time0){
        return std::string("Wrong snapshot timestamp.");
    }

    if (!frame0->force_full_range){
        return std::string("Didn't pass the full range setting to the conversion.");
    }

    //  Same frame: use the converted snapshot.
    VideoSnapshot again = manager.snapshot_latest_blocking();
    if (again.frame != snapshot.frame){
        return std::string("A second snapshot of the same frame wasn't the cached snapshot.");
    }
    if (conversions != 1){
        return std::format("Expected 1 conversion, got {}.", conversions.load());
    }

    //  New frame: convert it.
    WallClock time1 = time0 + std::chrono::milliseconds(5);
    full_range = false;
    auto frame1 = std::make_shared<SolidFrame>(time1, 0xff445566, &conversions);
    cache.push_frame(frame1);
    snapshot = manager.snapshot_latest_blocking();
    if (!is_color(snapshot, 0xff445566) || snapshot.timestamp != time1){
        return std::string("The snapshot isn't of the new frame.");
    }
    if (frame1->force_full_range){
        return std::string("Didn't read the full range setting for each conversion.");
    }
    if (conversions != 2){
        return std::format("Expected 2 conversions, got {}.", conversions.load());
    }
    return true;
}

UnitTestResult test_nonblocking(Logger& logger){
    VideoFrameCache cache(logger);
    SnapshotManager manager(logger, cache, &force_full_range);
    std::atomic<size_t> conversions(0);
    Gate gate;
    GateOpener opener(gate);

    //  Nothing is cached before the first conversion.
    VideoSnapshot snapshot = manager.snapshot_recent_nonblocking(WallClock::min());
    if (snapshot){
        return std::string("An empty cache returned a snapshot.");
    }

    WallClock time0 = current_time();
    cache.push_frame(std::make_shared<SolidFrame>(time0, 0xff112233, &conversions));

    snapshot = wait_for_snapshot(manager, WallClock::min());
    if (!is_color(snapshot, 0xff112233)){
        return std::string("No snapshot with the right pixels.");
    }
    if (snapshot.timestamp != time0){
        return std::string("Wrong snapshot timestamp.");
    }
    if (conversions != 1){
        return std::format("Expected 1 conversion, got {}.", conversions.load());
    }

    //  A snapshot of the latest frame is returned no matter how old it is.
    WallClock min_time = time0 + std::chrono::seconds(1);
    if (!is_color(manager.snapshot_recent_nonblocking(min_time), 0xff112233)){
        return std::string("Didn't return the snapshot of the latest frame.");
    }

    //  A newer frame is being converted. The cached snapshot is too old.
    gate.close();
    WallClock time1 = time0 + std::chrono::milliseconds(5);
    cache.push_frame(std::make_shared<SolidFrame>(time1, 0xff445566, &conversions, &gate));
    if (manager.snapshot_recent_nonblocking(min_time)){
        return std::string("Returned a snapshot older than the minimum time.");
    }
    if (manager.snapshot_recent_nonblocking(min_time)){
        return std::string("Returned a snapshot older than the minimum time while converting.");
    }

    //  The newer frame is done converting.
    gate.open();
    snapshot = wait_for_snapshot(manager, time1);
    if (!is_color(snapshot, 0xff445566) || snapshot.timestamp != time1){
        return std::string("The snapshot isn't of the new frame.");
    }
    if (conversions != 2){
        return std::format("Expected 2 conversions, got {}.", conversions.load());
    }
    return true;
}


class Test_SnapshotManager : public UnitTest{
public:
    using Function = UnitTestResult (*)(Logger&);

    Test_SnapshotManager(const char* name, Function function)
        : UnitTest(std::string("VideoPipeline::SnapshotManager - ") + name)
        , m_function(function)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        return m_function(logger);
    }

private:
    Function m_function;
};


}


void add_tests_SnapshotManager(UnitTestDatabase& database){
    database.add<Test_SnapshotManager>("cache", &test_cache);
    database.add<Test_SnapshotManager>("empty cache", &test_empty);
    database.add<Test_SnapshotManager>("blocking snapshot", &test_blocking);
    database.add<Test_SnapshotManager>("nonblocking snapshot", &test_nonblocking);
}



}
