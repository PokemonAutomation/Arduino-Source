/*  Video Frame Buffer Cache Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Checks that `make()` returns images of the requested resolution, that two
 *  live images of one resolution get distinct buffers, and that a buffer of a
 *  destroyed image goes back to its pool and is reused by the next `make()`.
 *
 */

#include <cstdint>
#include <string>
#include <vector>
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "VideoFrameBufferCache.h"
#include "VideoFrameBufferCache_Tests.h"

namespace PokemonAutomation{
namespace{



std::string check(bool condition, const std::string& message){
    return condition ? "" : message;
}



class Test_VideoFrameBufferCache_Reuse : public UnitTest{
public:
    Test_VideoFrameBufferCache_Reuse()
        : UnitTest("CommonFramework::VideoFrameBufferCache - make() reuses freed buffers")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t WIDTH = 4;
        constexpr size_t HEIGHT = 3;
        const Resolution resolution(WIDTH, HEIGHT);

        std::vector<std::string> errors;
        VideoFrameBufferCache& cache = VideoFrameBufferCache::instance();

        uint32_t* first = nullptr;
        uint32_t* second = nullptr;
        {
            ImageRGB32 a = cache.make(resolution);
            errors.push_back(check(a.width() == WIDTH, "width() should be the resolution's width."));
            errors.push_back(check(a.height() == HEIGHT, "height() should be the resolution's height."));
            first = a.data();
            first[0] = 0xff112233;
            errors.push_back(check(first[0] == 0xff112233, "The first pixel did not come back."));

            //  While `a` is live, the pool must hand out a different block.
            ImageRGB32 b = cache.make(resolution);
            second = b.data();
            errors.push_back(check(second != first, "Two live images should not share a buffer."));
            errors.push_back(check(b.width() == WIDTH && b.height() == HEIGHT, "The second image should match the resolution."));
            const size_t pixels_per_row = b.bytes_per_row() / sizeof(uint32_t);
            const size_t last = (HEIGHT - 1) * pixels_per_row + (WIDTH - 1);
            b.data()[last] = 0xff445566;
            errors.push_back(check(b.data()[last] == 0xff445566, "The last pixel did not come back."));
        }
        //  Both buffers are back in the pool, so the next `make()` reuses one.
        ImageRGB32 c = cache.make(resolution);
        errors.push_back(check(
            c.data() == first || c.data() == second,
            "A freed buffer should be reused instead of allocating a new one."
        ));
        c.data()[0] = 0xff778899;
        errors.push_back(check(c.data()[0] == 0xff778899, "The reused buffer did not come back."));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};



} // anonymous namespace



void add_tests_VideoFrameBufferCache(UnitTestDatabase& database){
    database.add<Test_VideoFrameBufferCache_Reuse>();
}



}