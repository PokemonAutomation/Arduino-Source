/*  Copied YUV Frame Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <string.h>
#include <format>
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "CopiedYUVFrame.h"
#include "CopiedYUVFrame_Tests.h"

namespace PokemonAutomation{
namespace{

//  Padding after each source row, so the copy must drop it.
constexpr size_t ROW_PADDING = 7;

const FramePixelFormat ALL_FORMATS[] = {
    FramePixelFormat::YUYV, FramePixelFormat::UYVY, FramePixelFormat::YUV420P,
    FramePixelFormat::YV12, FramePixelFormat::NV12, FramePixelFormat::NV21,
};

//  The row bytes and rows of plane "plane", written out here and not shared
//  with the code under test.
struct Shape{
    size_t row_bytes;
    size_t rows;
};
Shape plane_shape(FramePixelFormat pixel_format, size_t plane, size_t width, size_t height){
    const size_t cw = (width + 1) / 2;
    const size_t ch = (height + 1) / 2;
    switch (pixel_format){
    case FramePixelFormat::YUYV:
    case FramePixelFormat::UYVY:
        return {width * 2, height};
    case FramePixelFormat::YUV420P:
    case FramePixelFormat::YV12:
        return plane == 0 ? Shape{width, height} : Shape{cw, ch};
    case FramePixelFormat::NV12:
    case FramePixelFormat::NV21:
        return plane == 0 ? Shape{width, height} : Shape{cw * 2, ch};
    }
    return {0, 0};
}
size_t plane_count(FramePixelFormat pixel_format){
    switch (pixel_format){
    case FramePixelFormat::YUYV:
    case FramePixelFormat::UYVY:
        return 1;
    case FramePixelFormat::NV12:
    case FramePixelFormat::NV21:
        return 2;
    default:
        return 3;
    }
}


//  A frame of distinct bytes with padded rows, with its own memory.
struct SourceFrame{
    std::vector<uint8_t> planes[3];
    YUVFrameView view;

    SourceFrame(FramePixelFormat pixel_format, size_t width, size_t height, Kernels::YUVColorRange range){
        view.pixel_format = pixel_format;
        view.width = width;
        view.height = height;
        view.color_space = YUVFrameColorSpace::BT709;
        view.color_range = range;
        uint32_t seed = 12345;
        for (size_t c = 0; c < plane_count(pixel_format); c++){
            const Shape shape = plane_shape(pixel_format, c, width, height);
            const size_t stride = shape.row_bytes + ROW_PADDING;
            planes[c].resize(stride * shape.rows);
            for (uint8_t& byte : planes[c]){
                seed = seed * 1664525 + 1013904223;
                byte = (uint8_t)(seed >> 24);
            }
            view.planes[c] = {planes[c].data(), stride};
        }
    }

    //  Overwrite the memory, as a camera does once the frame is released.
    void clobber(){
        for (auto& plane : planes){
            memset(plane.data(), 0xaa, plane.size());
        }
    }
};


bool same_image(const ImageRGB32& a, const ImageRGB32& b){
    if (a.width() != b.width() || a.height() != b.height()){
        return false;
    }
    for (size_t y = 0; y < a.height(); y++){
        for (size_t x = 0; x < a.width(); x++){
            if (a.pixel(x, y) != b.pixel(x, y)){
                return false;
            }
        }
    }
    return true;
}

//  Return an error if the mapped planes aren't the source's rows, packed.
std::string check_planes(const YUVFrameView& mapped, const SourceFrame& source){
    const YUVFrameView& original = source.view;
    if (mapped.pixel_format != original.pixel_format || mapped.width != original.width || mapped.height != original.height ||
        mapped.color_space != original.color_space || mapped.color_range != original.color_range
    ){
        return "The mapped view changed the frame's description. ";
    }
    for (size_t c = 0; c < plane_count(original.pixel_format); c++){
        const Shape shape = plane_shape(original.pixel_format, c, original.width, original.height);
        if (mapped.planes[c].bytes_per_row != shape.row_bytes){
            return std::format("Plane {} stride is {}, not {}. ", c, mapped.planes[c].bytes_per_row, shape.row_bytes);
        }
        for (size_t row = 0; row < shape.rows; row++){
            if (memcmp(
                mapped.planes[c].data + row * shape.row_bytes,
                original.planes[c].data + row * original.planes[c].bytes_per_row,
                shape.row_bytes
            ) != 0){
                return std::format("Plane {} row {} differs. ", c, row);
            }
        }
    }
    return "";
}


//  Tests run in parallel; the buffer cache is global, and every test here
//  allocates from it, directly or through CopiedYUVFrame. They take this lock
//  for the whole check: one test's sizes must not change while another counts
//  buffers.
Mutex g_buffer_cache_lock;


class Test_CopiedYUVFrame : public UnitTest{
public:
    enum class Case{ Planes, Conversion, Unconvertible };

    Test_CopiedYUVFrame(const char* name, Case test_case)
        : UnitTest(std::string("VideoPipeline::CopiedYUVFrame - ") + name)
        , m_case(test_case)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::lock_guard<Mutex> lg(g_buffer_cache_lock);
        const WallClock timestamp = WallClock() + std::chrono::seconds(42);
        for (FramePixelFormat pixel_format : ALL_FORMATS){
            const std::string name = std::to_string((int)pixel_format) + ": ";
            const size_t width = m_case == Case::Unconvertible ? 17 : 18;
            const size_t height = m_case == Case::Unconvertible ? 5 : 6;
            //  The mapped range is checked as full. Conversion needs limited, so that the
            //  force-full-range flag changes the image.
            SourceFrame source(
                pixel_format, width, height,
                m_case == Case::Planes ? Kernels::YUVColorRange::Full : Kernels::YUVColorRange::Limited
            );

            //  The expected images, before the source memory is overwritten.
            const ImageRGB32 expected_limited = convert_YUV_frame_to_ImageRGB32(source.view, false);
            const ImageRGB32 expected_full = convert_YUV_frame_to_ImageRGB32(source.view, true);

            SourceFrame original = source;  //  Keep the bytes for the comparison.
            original.view = source.view;
            for (size_t c = 0; c < plane_count(pixel_format); c++){
                original.view.planes[c].data = original.planes[c].data();
            }

            auto frame = std::make_unique<CopiedYUVFrame>(timestamp, source.view);
            source.clobber();
            if (frame->timestamp != timestamp){
                return name + "The timestamp changed.";
            }

            switch (m_case){
            case Case::Planes:{
                std::unique_ptr<MappedYUVFrame> mapped = frame->map_YUV();
                if (!mapped){
                    return name + "No mapping.";
                }
                const std::string error = check_planes(mapped->view(), original);
                if (!error.empty()){
                    return name + error;
                }
                break;
            }
            case Case::Conversion:{
                //  The mapping outlives the frame.
                std::unique_ptr<MappedYUVFrame> mapped = frame->map_YUV();
                const ImageRGB32 limited = frame->to_ImageRGB32(false);
                const ImageRGB32 full = frame->to_ImageRGB32(true);
                frame.reset();
                if (!mapped){
                    return name + "No mapping.";
                }
                if (!same_image(limited, expected_limited) || !same_image(full, expected_full)){
                    return name + "to_ImageRGB32() differs from converting the source.";
                }
                if (!same_image(convert_YUV_frame_to_ImageRGB32(mapped->view(), false), expected_limited)){
                    return name + "The mapped view converts differently.";
                }
                if (same_image(limited, full)){
                    return name + "The range flag changed nothing, so the test doesn't tell them apart.";
                }
                break;
            }
            case Case::Unconvertible:
                //  An odd width: the kernels can't convert it, so say so, and don't map it.
                if (frame->map_YUV() || frame->to_ImageRGB32(false)){
                    return name + "An unconvertible frame was converted or mapped.";
                }
                break;
            }
        }
        return true;
    }

private:
    Case m_case;
};


class Test_CopiedYUVFrameBufferCache : public UnitTest{
public:
    enum class Case{ Reuse, Limit, Distinct, SizeChange, Frames, OutlivesSource, Threads };

    Test_CopiedYUVFrameBufferCache(const char* name, Case test_case)
        : UnitTest(std::string("VideoPipeline::CopiedYUVFrameBufferCache - ") + name)
        , m_case(test_case)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::lock_guard<Mutex> lg(g_buffer_cache_lock);
        //  Each case uses its own size, so the cases do not affect each other
        //  through the cache, which outlives all of them.
        size_t BYTES = 4096;
        const WallClock timestamp = WallClock() + std::chrono::seconds(42);
        switch (m_case){
        case Case::Reuse:{
            for (size_t i = 0; i < 50; i++){
                std::shared_ptr<uint8_t[]> buffer = CopiedYUVFrameBufferCache::allocate(BYTES);
                memset(buffer.get(), (int)i, BYTES);
            }
            if (CopiedYUVFrameBufferCache::buffers(BYTES) != 1){
                return std::format("One buffer at a time made {} buffers.", CopiedYUVFrameBufferCache::buffers(BYTES));
            }
            for (size_t i = 0; i < 10; i++){
                std::shared_ptr<uint8_t[]> held[3];
                for (std::shared_ptr<uint8_t[]>& buffer : held){
                    buffer = CopiedYUVFrameBufferCache::allocate(BYTES);
                }
            }
            if (CopiedYUVFrameBufferCache::buffers(BYTES) != 3){
                return std::format("Three buffers at a time made {} buffers.", CopiedYUVFrameBufferCache::buffers(BYTES));
            }
            return true;
        }
        case Case::Limit:{
            BYTES = 4200;
            std::vector<std::shared_ptr<uint8_t[]>> held;
            for (size_t i = 0; i < CopiedYUVFrameBufferCache::MAX_IDLE_BUFFERS + 5; i++){
                held.emplace_back(CopiedYUVFrameBufferCache::allocate(BYTES));
            }
            if (CopiedYUVFrameBufferCache::buffers(BYTES) != held.size()){
                return "The cache lost count of the buffers in use.";
            }
            held.clear();
            if (CopiedYUVFrameBufferCache::buffers(BYTES) != CopiedYUVFrameBufferCache::MAX_IDLE_BUFFERS){
                return std::format("The cache kept {} unused buffers.", CopiedYUVFrameBufferCache::buffers(BYTES));
            }
            return true;
        }
        case Case::Distinct:{
            BYTES = 4304;
            std::shared_ptr<uint8_t[]> held[4];
            for (size_t i = 0; i < 4; i++){
                held[i] = CopiedYUVFrameBufferCache::allocate(BYTES);
                memset(held[i].get(), (int)i + 1, BYTES);
            }
            //  Give one back and take it again while the others are in use.
            held[1].reset();
            held[1] = CopiedYUVFrameBufferCache::allocate(BYTES);
            memset(held[1].get(), 2, BYTES);
            for (size_t i = 0; i < 4; i++){
                for (size_t b = 0; b < BYTES; b++){
                    if (held[i][b] != (i == 1 ? 2 : i + 1)){
                        return std::format("Buffer {} was written through another buffer.", i);
                    }
                }
            }
            return true;
        }
        case Case::SizeChange:{
            BYTES = 4400;
            std::shared_ptr<uint8_t[]> small = CopiedYUVFrameBufferCache::allocate(BYTES);
            memset(small.get(), 1, BYTES);
            std::shared_ptr<uint8_t[]> large = CopiedYUVFrameBufferCache::allocate(2 * BYTES);
            //  Before writing: a buffer of the old size would be too small.
            if (CopiedYUVFrameBufferCache::buffers(BYTES) != 0){
                return "A buffer of the old size was counted with the new size.";
            }
            memset(large.get(), 2, 2 * BYTES);
            for (size_t b = 0; b < BYTES; b++){
                if (small[b] != 1){
                    return "The older buffer was overwritten.";
                }
            }
            //  The old size is no longer served: its buffer goes straight back
            //  to the allocator instead of waiting idle in the cache.
            small.reset();
            large.reset();
            if (CopiedYUVFrameBufferCache::buffers(2 * BYTES) != 1){
                return "The new buffer was not kept.";
            }
            //  No bytes at all is still a buffer.
            std::shared_ptr<uint8_t[]> empty = CopiedYUVFrameBufferCache::allocate(0);
            if (!empty || CopiedYUVFrameBufferCache::buffers(0) != 1){
                return "No buffer for 0 bytes.";
            }
            return true;
        }
        case Case::Frames:{
            //  The same total bytes in two layouts, so the second reuses the
            //  first's buffer.
            const size_t FRAME_BYTES = 216;
            const FramePixelFormat formats[] = {FramePixelFormat::YUYV, FramePixelFormat::NV12};
            const size_t widths[] = {18, 24};
            for (size_t i = 0; i < 2; i++){
                SourceFrame source(formats[i], widths[i], 6, Kernels::YUVColorRange::Full);
                const SourceFrame original(formats[i], widths[i], 6, Kernels::YUVColorRange::Full);
                const CopiedYUVFrame frame(timestamp, source.view);
                source.clobber();
                std::unique_ptr<MappedYUVFrame> mapped = frame.map_YUV();
                if (!mapped){
                    return "No mapping.";
                }
                const std::string error = check_planes(mapped->view(), original);
                if (!error.empty()){
                    return std::format("Frame {}: {}", i, error);
                }
            }
            if (CopiedYUVFrameBufferCache::buffers(FRAME_BYTES) != 1){
                return std::format("Two frames, one at a time, made {} buffers.", CopiedYUVFrameBufferCache::buffers(FRAME_BYTES));
            }
            return true;
        }
        case Case::OutlivesSource:{
            //  The mapping holds the buffer after the frame and its source are
            //  gone. The cache outlives all of them, so this is always sound;
            //  reading the bytes proves the memory was not freed or reused.
            SourceFrame source(FramePixelFormat::YUYV, 18, 6, Kernels::YUVColorRange::Full);
            const SourceFrame original(FramePixelFormat::YUYV, 18, 6, Kernels::YUVColorRange::Full);
            auto frame = std::make_unique<CopiedYUVFrame>(timestamp, source.view);
            std::unique_ptr<MappedYUVFrame> mapped = frame->map_YUV();
            frame.reset();
            source.clobber();
            if (!mapped){
                return "No mapping.";
            }
            const std::string error = check_planes(mapped->view(), original);
            if (!error.empty()){
                return error;
            }
            return true;
        }
        case Case::Threads:{
            //  Real contention on the cache's mutex and on the deleter's
            //  cross-thread return: N threads hammer one size at once, so
            //  buffers circulate between threads. This case holds the test
            //  lock, so no other cache test runs beside it; the concurrency
            //  is inside the case.
            BYTES = 4700;
            constexpr size_t THREAD_COUNT = 4;
            constexpr size_t ITERATIONS = 500;
            std::atomic<bool> failed{false};
            std::vector<std::thread> threads;
            threads.reserve(THREAD_COUNT);
            for (size_t t = 0; t < THREAD_COUNT; t++){
                threads.emplace_back([&failed, &BYTES, t]{
                    for (size_t i = 0; i < ITERATIONS && !failed.load(); i++){
                        std::shared_ptr<uint8_t[]> buffer = CopiedYUVFrameBufferCache::allocate(BYTES);
                        memset(buffer.get(), (int)(t + 1), BYTES);
                        //  While this buffer is live no other thread can hold
                        //  it, so its bytes must still be this thread's.
                        std::this_thread::yield();
                        for (size_t b = 0; b < BYTES; b++){
                            if (buffer[b] != (uint8_t)(t + 1)){
                                failed = true;
                                return;
                            }
                        }
                    }
                });
            }
            for (std::thread& thread : threads){
                thread.join();
            }
            if (failed){
                return "A thread read another thread's bytes through a buffer it held.";
            }
            return true;
        }
        }
        return "Unknown case.";
    }

private:
    Case m_case;
};


}


void add_tests_CopiedYUVFrame(UnitTestDatabase& database){
    {
        using Case = Test_CopiedYUVFrameBufferCache::Case;
        database.add<Test_CopiedYUVFrameBufferCache>("Reuse", Case::Reuse);
        database.add<Test_CopiedYUVFrameBufferCache>("Limit", Case::Limit);
        database.add<Test_CopiedYUVFrameBufferCache>("Distinct", Case::Distinct);
        database.add<Test_CopiedYUVFrameBufferCache>("SizeChange", Case::SizeChange);
        database.add<Test_CopiedYUVFrameBufferCache>("Frames", Case::Frames);
        database.add<Test_CopiedYUVFrameBufferCache>("OutlivesSource", Case::OutlivesSource);
        database.add<Test_CopiedYUVFrameBufferCache>("Threads", Case::Threads);
    }
    using Case = Test_CopiedYUVFrame::Case;
    database.add<Test_CopiedYUVFrame>("Planes", Case::Planes);
    database.add<Test_CopiedYUVFrame>("Conversion", Case::Conversion);
    database.add<Test_CopiedYUVFrame>("Unconvertible", Case::Unconvertible);
}



}
