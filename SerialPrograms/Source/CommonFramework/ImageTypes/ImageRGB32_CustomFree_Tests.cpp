/*  Image (RGB32) custom free Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Checks that the view covers the whole buffer, that an `ImageRGB32` built from
 *  one works, that the destructor calls the freer, and that moves take over the
 *  buffer without freeing it twice.
 *
 */

#include <memory>
#include <string>
#include <vector>
#include "Common/Compiler.h"
#include "Common/Cpp/Containers/AlignedMalloc.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "ImageRGB32_CustomFree.h"
#include "ImageRGB32_CustomFree_Tests.h"

namespace PokemonAutomation{
namespace{



std::string check(bool condition, const std::string& message){
    return condition ? "" : message;
}



class Test_ImageRGB32_CustomFree_Basic : public UnitTest{
public:
    Test_ImageRGB32_CustomFree_Basic()
        : UnitTest("CommonFramework::ImageRGB32_CustomFree - Buffer, view and freer")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t WIDTH = 4;
        constexpr size_t HEIGHT = 3;

        std::vector<std::string> errors;
        int freed = 0;
        //  A padded stride, like the cache uses: rows rounded up to PA_ALIGNMENT.
        const size_t bytes_per_row = ImageViewPlanar32(WIDTH, HEIGHT).bytes_per_row();
        const size_t pixels_per_row = bytes_per_row / sizeof(uint32_t);
        const size_t last = (HEIGHT - 1) * pixels_per_row + (WIDTH - 1);
        void* buffer = aligned_malloc(bytes_per_row * HEIGHT, PA_ALIGNMENT);
        {
            ImageRGB32 image(std::make_unique<ImageRGB32_CustomFree>(
                buffer, bytes_per_row, WIDTH, HEIGHT, [&freed]{ freed++; }
            ));
            errors.push_back(check(image.width() == WIDTH, "width() should be the buffer's width."));
            errors.push_back(check(image.height() == HEIGHT, "height() should be the buffer's height."));
            errors.push_back(check(image.bytes_per_row() == bytes_per_row, "bytes_per_row() should be the one the constructor was given."));

            image.data()[0] = 0xff112233;
            image.data()[last] = 0xff445566;
            errors.push_back(check(image.data()[0] == 0xff112233, "The first pixel did not come back."));
            errors.push_back(check(image.data()[last] == 0xff445566, "The last pixel did not come back."));
        }
        //  The ImageRGB32 is gone, so the owner is gone, and its freer ran.
        errors.push_back(check(freed == 1, "The destructor should call the freer once."));

        //  The owner reports the bytes_per_row it was given as-is: a packed stride
        //  is not rounded up to PA_ALIGNMENT.
        {
            const size_t packed = WIDTH * sizeof(uint32_t);
            void* buffer2 = aligned_malloc(packed * HEIGHT, PA_ALIGNMENT);
            ImageRGB32_CustomFree owner(buffer2, packed, WIDTH, HEIGHT, []{});
            errors.push_back(check(owner.get_view().bytes_per_row() == packed, "get_view() should report the bytes_per_row it was given, unrounded."));
        }

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_ImageRGB32_CustomFree_Move : public UnitTest{
public:
    Test_ImageRGB32_CustomFree_Move()
        : UnitTest("CommonFramework::ImageRGB32_CustomFree - Moves take over the buffer")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t SIZE = 2 * 2;
        constexpr size_t BYTES_PER_ROW = 2 * sizeof(uint32_t);
        std::vector<std::string> errors;

        int freed_a = 0;
        int freed_c = 0;
        int freed_d = 0;
        void* buffer_a = aligned_malloc(SIZE * sizeof(uint32_t), PA_ALIGNMENT);
        void* buffer_c = aligned_malloc(SIZE * sizeof(uint32_t), PA_ALIGNMENT);
        void* buffer_d = aligned_malloc(SIZE * sizeof(uint32_t), PA_ALIGNMENT);
        {
            //  Move construction: `b` takes `a`'s buffer, and `a` is left empty.
            ImageRGB32_CustomFree a(buffer_a, BYTES_PER_ROW, 2, 2, [&freed_a]{ freed_a++; });
            ImageRGB32_CustomFree b(std::move(a));
            errors.push_back(check(b.get_view().data() == buffer_a, "The moved-to owner should have the buffer."));
            errors.push_back(check(!a.get_view(), "The moved-from owner should have no buffer."));

            //  Move assignment into an owner that holds a buffer: the assignment
            //  frees the target's own buffer first, then takes over.
            ImageRGB32_CustomFree c(buffer_c, BYTES_PER_ROW, 2, 2, [&freed_c]{ freed_c++; });
            ImageRGB32_CustomFree d(buffer_d, BYTES_PER_ROW, 2, 2, [&freed_d]{ freed_d++; });
            d = std::move(c);
            errors.push_back(check(freed_d == 1, "Move assignment should free the target's own buffer."));
            errors.push_back(check(d.get_view().data() == buffer_c, "The assigned owner should have the new buffer."));
            errors.push_back(check(!c.get_view(), "The moved-from owner should have no buffer."));
        }
        //  Each buffer is freed exactly once, by the owner that ended up with it.
        errors.push_back(check(freed_a == 1, "buffer_a should be freed once, by `b`."));
        errors.push_back(check(freed_c == 1, "buffer_c should be freed once, by `d`."));
        errors.push_back(check(freed_d == 1, "buffer_d should be freed once, by the move assignment."));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};



} //  anonymous namespace



void add_tests_ImageRGB32_CustomFree(UnitTestDatabase& database){
    database.add<Test_ImageRGB32_CustomFree_Basic>();
    database.add<Test_ImageRGB32_CustomFree_Move>();
}



}