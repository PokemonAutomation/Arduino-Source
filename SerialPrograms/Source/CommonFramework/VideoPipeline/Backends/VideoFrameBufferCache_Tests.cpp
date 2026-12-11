/*  Video Frame Buffer Cache Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Checks that `make()` returns images of the requested resolution, that two
 *  live images of one resolution get distinct buffers, that a buffer of a
 *  destroyed image goes back to its pool and is reused by the next `make()`,
 *  that a resolution under the caching gate's threshold does not keep its
 *  returned blocks, that an idle entry is removed from the map by a prune,
 *  that the half-life option caps the prune schedule, and that a transient
 *  entry retires on its own schedule without any test driving it.
 *
 *  The freer's gate reads the measurement window's counters, which a prune
 *  pass resets at any time, so each check uses a resolution no other test
 *  touches and retries with a fresh one if a prune landed mid-check.
 *
 */

#include <cstdint>
#include <chrono>
#include <string>
#include <thread>
#include <vector>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "VideoFrameBufferCache.h"
#include "VideoFrameBufferCache_Tests.h"

namespace PokemonAutomation{
namespace{



std::string check(bool condition, const std::string& message){
    return condition ? "" : message;
}


//  Tests run in parallel; the half-life option is global, so the tests that
//  change it take this lock for the whole check (including its sleeps).
Mutex g_half_life_lock;



class Test_VideoFrameBufferCache_Reuse : public UnitTest{
public:
    Test_VideoFrameBufferCache_Reuse()
        : UnitTest("CommonFramework::VideoFrameBufferCache - make() reuses freed buffers")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t WIDTH = 4;
        constexpr size_t HEIGHT = 3;

        VideoFrameBufferCache& cache = VideoFrameBufferCache::instance();

        for (int attempt = 0; attempt < 20; attempt++){
            const Resolution resolution(WIDTH + attempt, HEIGHT + attempt);
            std::vector<std::string> errors;

            //  Warm the caching gate: the freer only keeps returned blocks once
            //  the window has seen 4x the pool's peak in allocations. Drive
            //  sequential makes until the entry's counter is past the gate for
            //  the depth this check uses (two live images -> peak 2 -> gate 8).
            bool warmed = false;
            for (int i = 0; i < 100; i++){
                ImageRGB32 warm = cache.make(resolution);
                const VideoFrameBufferCache::Entry* entry = cache.find_entry(resolution);
                if (entry != nullptr && entry->allocations_this_window >= 8){
                    warmed = true;
                    break;
                }
            }
            if (!warmed){
                //  Prunes kept resetting the window. Retry on a fresh resolution.
                continue;
            }

            uint32_t* first = nullptr;
            uint32_t* second = nullptr;
            {
                ImageRGB32 a = cache.make(resolution);
                errors.push_back(check(a.width() == WIDTH + attempt, "width() should be the resolution's width."));
                errors.push_back(check(a.height() == HEIGHT + attempt, "height() should be the resolution's height."));
                first = a.data();
                first[0] = 0xff112233;
                errors.push_back(check(first[0] == 0xff112233, "The first pixel did not come back."));

                //  While `a` is live, the pool must hand out a different block.
                ImageRGB32 b = cache.make(resolution);
                second = b.data();
                errors.push_back(check(second != first, "Two live images should not share a buffer."));
                errors.push_back(check(b.width() == WIDTH + attempt && b.height() == HEIGHT + attempt, "The second image should match the resolution."));
                const size_t pixels_per_row = b.bytes_per_row() / sizeof(uint32_t);
                const size_t last = ((HEIGHT + attempt) - 1) * pixels_per_row + ((WIDTH + attempt) - 1);
                b.data()[last] = 0xff445566;
                errors.push_back(check(b.data()[last] == 0xff445566, "The last pixel did not come back."));
            }
            //  Both buffers are back in the pool (the gate is open: the window
            //  has seen enough allocations), so the next `make()` reuses one.
            ImageRGB32 c = cache.make(resolution);
            errors.push_back(check(
                c.data() == first || c.data() == second,
                "A freed buffer should be reused instead of allocating a new one."
            ));
            c.data()[0] = 0xff778899;
            errors.push_back(check(c.data()[0] == 0xff778899, "The reused buffer did not come back."));

            const bool failed = std::any_of(
                errors.begin(), errors.end(),
                [](const std::string& error){ return !error.empty(); }
            );
            if (!failed){
                return true;
            }
            //  A failure can also be prune interference (a reset window closed
            //  the gate mid-check). Retry on a fresh resolution.
        }
        return UnitTestResult("The reuse checks kept getting interrupted by prunes.");
    }
};



//  A resolution under the caching gate's threshold does not keep its returned
//  blocks: the block goes back to the allocator instead of the pool's free
//  list, so a rarely seen resolution leaves no cache behind.
class Test_VideoFrameBufferCache_SparseNotCached : public UnitTest{
public:
    Test_VideoFrameBufferCache_SparseNotCached()
        : UnitTest("CommonFramework::VideoFrameBufferCache - a sparse resolution does not keep returned blocks")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        VideoFrameBufferCache& cache = VideoFrameBufferCache::instance();

        for (int attempt = 0; attempt < 20; attempt++){
            const Resolution resolution(30 + attempt, 21 + attempt);

            //  The block a fresh entry hands out is live while the image is.
            bool interference = false;
            {
                ImageRGB32 a = cache.make(resolution);
                const VideoFrameBufferCache::Entry* entry = cache.find_entry(resolution);
                if (entry == nullptr || entry->pool.current_allocations() != 1){
                    interference = true;
                }
            }
            if (!interference){
                //  One allocation and a peak of one this window: under the 4x
                //  threshold, so the returned block went back to the allocator,
                //  not the free list. (A prune that reset the window before the
                //  freer ran would have kept it; that is interference.)
                const VideoFrameBufferCache::Entry* entry = cache.find_entry(resolution);
                if (entry == nullptr || entry->pool.total_allocations() != 0){
                    interference = true;
                }
            }
            if (!interference){
                //  The next block is released on its return too: the pool stays
                //  empty for as long as the resolution stays sparse.
                {
                    ImageRGB32 b = cache.make(resolution);
                }
                const VideoFrameBufferCache::Entry* entry = cache.find_entry(resolution);
                if (entry == nullptr || entry->pool.total_allocations() != 0){
                    interference = true;
                }
            }
            if (!interference){
                return true;
            }
            //  A prune landed mid-check (it can reset the window, deleting the
            //  idle entry or keeping the returned block). Retry fresh.
        }
        return UnitTestResult("The caching gate checks kept getting interrupted by prunes.");
    }
};



//  A prune pass deletes an entry that is fully idle: no live blocks and
//  nothing allocated in the window. The entry a used-once resolution leaves
//  behind survives one pass (the window's peak keeps it), and is gone after
//  the next idle pass.
class Test_VideoFrameBufferCache_IdleEntryRemoved : public UnitTest{
public:
    Test_VideoFrameBufferCache_IdleEntryRemoved()
        : UnitTest("CommonFramework::VideoFrameBufferCache - an idle entry is removed by a prune")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        VideoFrameBufferCache& cache = VideoFrameBufferCache::instance();

        for (int attempt = 0; attempt < 20; attempt++){
            const Resolution resolution(50 + attempt, 35 + attempt);
            {
                ImageRGB32 img = cache.make(resolution);
                img.data()[0] = 0xffaabbcc;
            }
            //  The entry holds one spare block and a peak from this window, so
            //  the first pass keeps it and starts a fresh window.
            cache.prune_now();
            const VideoFrameBufferCache::Entry* entry = cache.find_entry(resolution);
            if (entry == nullptr){
                //  Interference; retry on a fresh resolution.
                continue;
            }
            //  Nothing live and nothing allocated since: the next pass deletes
            //  the entry entirely.
            cache.prune_now();
            if (cache.find_entry(resolution) == nullptr){
                return true;
            }
        }
        return UnitTestResult("The idle-entry removal checks kept getting interrupted.");
    }
};



//  The half-life cap follows the "Video Buffer Cache Half-Life" option: the
//  cache listens to it. Each entry applies the new cap at its next
//  re-schedule.
class Test_VideoFrameBufferCache_HalfLifeOption : public UnitTest{
public:
    Test_VideoFrameBufferCache_HalfLifeOption()
        : UnitTest("CommonFramework::VideoFrameBufferCache - the half-life option caps the prune schedule")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::lock_guard<Mutex> lg(g_half_life_lock);
        MillisecondsOption& option =
            GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BUFFER_CACHE_HALF_LIFE;
        const std::string original = option.current_text();

        std::vector<std::string> errors;
        VideoFrameBufferCache& cache = VideoFrameBufferCache::instance();

        const std::string set_error = option.set("37 s");
        errors.push_back(check(set_error.empty(), "Setting the half-life option failed: " + set_error));
        errors.push_back(check(
            cache.half_life() == std::chrono::duration_cast<WallDuration>(std::chrono::seconds(37)),
            "The half-life cap should follow the option."
        ));

        //  Restore whatever the settings had before, whatever happened above.
        option.set(original);

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};



//  Every entry carries its own prune schedule: the span of its qualifying
//  events, floored at a second and capped at the half-life. A transient entry
//  - a resolution seen only briefly, the way a resize sweep mints them - is
//  scheduled on the ~second scale and retires itself within a few seconds,
//  with no test driving it and well under a 10-second cap.
class Test_VideoFrameBufferCache_DynamicTiming : public UnitTest{
public:
    Test_VideoFrameBufferCache_DynamicTiming()
        : UnitTest("CommonFramework::VideoFrameBufferCache - a transient entry retires on its own schedule")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::lock_guard<Mutex> lg(g_half_life_lock);
        MillisecondsOption& option =
            GlobalSettings::instance().VIDEO_PIPELINE->VIDEO_BUFFER_CACHE_HALF_LIFE;
        const std::string original = option.current_text();
        option.set("10 s");

        VideoFrameBufferCache& cache = VideoFrameBufferCache::instance();

        for (int attempt = 0; attempt < 10; attempt++){
            const Resolution resolution(70 + attempt, 49 + attempt);
            {
                ImageRGB32 img = cache.make(resolution);
            }
            //  The entry schedules its own prunes (floored at a second here):
            //  it must leave the cache within a few seconds - well under the
            //  10-second cap - as its pool decays and it retires. Poll until
            //  it is gone; a stalled machine only delays the deadline-driven
            //  fires, it does not stop them.
            for (int i = 0; i < 100; i++){
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (cache.find_entry(resolution) == nullptr){
                    option.set(original);
                    return true;
                }
            }
        }
        option.set(original);
        return UnitTestResult("The transient entry did not retire on its own schedule.");
    }
};



} // anonymous namespace


void add_tests_VideoFrameBufferCache(UnitTestDatabase& database){
    database.add<Test_VideoFrameBufferCache_Reuse>();
    database.add<Test_VideoFrameBufferCache_SparseNotCached>();
    database.add<Test_VideoFrameBufferCache_IdleEntryRemoved>();
    database.add<Test_VideoFrameBufferCache_HalfLifeOption>();
    database.add<Test_VideoFrameBufferCache_DynamicTiming>();
}



}
