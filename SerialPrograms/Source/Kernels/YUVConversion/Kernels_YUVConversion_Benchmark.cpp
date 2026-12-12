/*  YUV Conversion Benchmark Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Benchmarks the YUV to RGB kernels of `frame_to_ImageRGB32()` against Qt's own
 *  `QVideoFrame::toImage()`, one 3840x2160 frame at a time on one thread. Each test
 *  always passes: it logs how long the conversion takes and returns success.
 *
 *  The `QVideoFrame`s need no video feed: each one wraps plain memory through a
 *  `QAbstractVideoBuffer` of our own (see `BenchmarkVideoBuffer`), which is all
 *  `map()`, `bits()` and `toImage()` read. Nothing about the input is timed: the
 *  benchmark builds every `QVideoFrame` and the YUV planes before the timing starts.
 *  The output is taken the way production takes it. `frame_to_ImageRGB32()` gets
 *  its buffer from `VideoFrameBufferCache`, which reuses one block across frames of
 *  the same resolution, so there is no per-frame allocation on our side. Qt's
 *  `QVideoFrame::toImage()` still allocates its `QImage` for every frame.
 *
 *  `toImage()` caches its result in the `QVideoFrame` and would report ~0 ms for
 *  every conversion of a frame it already converted, so the Qt baseline converts one
 *  pre-built frame per iteration.
 *
 */

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include <QAbstractVideoBuffer>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/CpuId/CpuId.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/VideoPipeline/Backends/VideoFrameBufferCache.h"
#include "Kernels_YUVConversion_Core.h"
#include "Kernels_YUVConversion_Benchmark.h"

namespace PokemonAutomation{
namespace Kernels{
namespace{



//  One implementation of the YUV kernels: its name in the test names, and its function
//  for each layout. The same struct `Kernels_YUVConversion_Tests.cpp` uses.
struct YUVConversionImplementation{
    std::string name;
    decltype(&convert_YUY2_to_RGB32) convert_YUY2;
    decltype(&convert_UYVY_to_RGB32) convert_UYVY;
    decltype(&convert_YUV420P_to_RGB32) convert_YUV420P;
    decltype(&convert_NV12_to_RGB32) convert_NV12;
};

//  The YUV formats `frame_to_ImageRGB32()` converts, named as its switch names them.
enum class BenchmarkFormat{
    YUYV,       //  Packed 4:2:2: Y0 Cb Y1 Cr
    UYVY,       //  Packed 4:2:2: Cb Y0 Cr Y1
    YUV420P,    //  Planar 4:2:0: a Y plane, a Cb plane and a Cr plane
    YV12,       //  YUV420P with the two chroma planes swapped
    NV12,       //  Semi-planar 4:2:0: a Y plane and a plane of Cb Cr pairs
    NV21,       //  Semi-planar 4:2:0: a Y plane and a plane of Cr Cb pairs
};
const BenchmarkFormat ALL_BENCHMARK_FORMATS[] = {
    BenchmarkFormat::YUYV,
    BenchmarkFormat::UYVY,
    BenchmarkFormat::YUV420P,
    BenchmarkFormat::YV12,
    BenchmarkFormat::NV12,
    BenchmarkFormat::NV21,
};

std::string get_format_name(BenchmarkFormat format){
    switch (format){
    case BenchmarkFormat::YUYV:    return "YUYV";
    case BenchmarkFormat::UYVY:    return "UYVY";
    case BenchmarkFormat::YUV420P: return "YUV420P";
    case BenchmarkFormat::YV12:    return "YV12";
    case BenchmarkFormat::NV12:    return "NV12";
    case BenchmarkFormat::NV21:    return "NV21";
    }
    return "Unknown";
}

QVideoFrameFormat::PixelFormat format_to_QPixelFormat(BenchmarkFormat format){
    switch (format){
    case BenchmarkFormat::YUYV:    return QVideoFrameFormat::Format_YUYV;
    case BenchmarkFormat::UYVY:    return QVideoFrameFormat::Format_UYVY;
    case BenchmarkFormat::YUV420P: return QVideoFrameFormat::Format_YUV420P;
    case BenchmarkFormat::YV12:    return QVideoFrameFormat::Format_YV12;
    case BenchmarkFormat::NV12:    return QVideoFrameFormat::Format_NV12;
    case BenchmarkFormat::NV21:    return QVideoFrameFormat::Format_NV21;
    }
    return QVideoFrameFormat::Format_Invalid;
}



//  The frame to convert: 3840x2160, 4K.
constexpr size_t BENCHMARK_WIDTH = 3840;
constexpr size_t BENCHMARK_HEIGHT = 2160;

//  Conversions to run before timing, to warm up caches and branch predictors, and
//  timed conversions to average over. Every kernel converts one 4K frame in single
//  digit milliseconds, and Qt's takes tens, so 20 timed frames keep each test under
//  about a second even for the slowest.
constexpr size_t BENCHMARK_WARMUP_ITERATIONS = 2;
constexpr size_t BENCHMARK_ITERATIONS = 20;

//  Threads this benchmark claims from `ParallelUnitTestRunner`, which caps how many
//  tests run at once (`std::thread::hardware_concurrency() * 2` by default). The runner
//  dispatches a test that does not fit its thread limit only when no other test is
//  running, and once a test is running, nothing else can start while it does. So a
//  test that claims more threads than any machine has runs on an otherwise idle
//  machine, alone: the right way to time one conversion at a time. There is no flag
//  for this; other tests, like the socket and HTTP server ones, claim extra threads
//  the same way.
constexpr size_t BENCHMARK_ISOLATION_THREADS = size_t(1) << 40;

//  The coefficients `frame_to_ImageRGB32()` uses for a frame that declares nothing:
//  an undeclared frame taller than 576 is BT.709, and the range defaults to limited.
const YUVCoefficients BENCHMARK_COEFFICIENTS = yuv_coefficients(YUVColorSpace::BT709, YUVColorRange::Limited);



//  One plane of a YUV frame: plain memory of the size and stride a capture card would
//  give it, with no padding.
class BenchmarkYUVFrame{
public:
    BenchmarkYUVFrame(BenchmarkFormat format){
        const size_t width = BENCHMARK_WIDTH;
        const size_t height = BENCHMARK_HEIGHT;
        switch (format){
        case BenchmarkFormat::YUYV:
        case BenchmarkFormat::UYVY:
            m_planes.emplace_back(width * 2 * height, width * 2);
            break;
        case BenchmarkFormat::YUV420P:
        case BenchmarkFormat::YV12:
            m_planes.emplace_back(width * height, width);
            m_planes.emplace_back(width * height / 4, width / 2);
            m_planes.emplace_back(width * height / 4, width / 2);
            break;
        case BenchmarkFormat::NV12:
        case BenchmarkFormat::NV21:
            m_planes.emplace_back(width * height, width);
            m_planes.emplace_back(width * height / 2, width);
            break;
        }
    }

    size_t plane_count() const{ return m_planes.size(); }
    const uint8_t* plane(size_t i) const{ return m_planes[i].data(); }
    size_t bytes_per_row(size_t i) const{ return m_planes[i].bytes_per_row(); }
    size_t plane_bytes(size_t i) const{ return m_planes[i].m_bytes.size(); }

    //  Set every byte of every plane to a random value. The kernels have no branches
    //  on the data, so any bytes time the same, but random bytes also stand for a
    //  real video signal's noise.
    void fill_random(){
        std::mt19937 generator(1234);
        std::uniform_int_distribution<int> byte_distribution(0, 255);
        for (BenchmarkPlane& plane : m_planes){
            for (size_t c = 0; c < plane.m_bytes.size(); c++){
                plane.m_bytes[c] = (uint8_t)byte_distribution(generator);
            }
        }
    }

private:
    struct BenchmarkPlane{
        BenchmarkPlane(size_t bytes, size_t bytes_per_row)
            : m_bytes(bytes)
            , m_bytes_per_row(bytes_per_row)
        {}
        std::vector<uint8_t> m_bytes;
        size_t m_bytes_per_row;

        const uint8_t* data() const{ return m_bytes.data(); }
        size_t bytes_per_row() const{ return m_bytes_per_row; }
    };

    std::vector<BenchmarkPlane> m_planes;
};



//  A `QAbstractVideoBuffer` over memory the benchmark already owns, so a `QVideoFrame`
//  can wrap it without a video feed. `QVideoFrame::map()`, `bits()` and `toImage()`
//  read exactly what `map()` returns here.
class BenchmarkVideoBuffer final : public QAbstractVideoBuffer{
public:
    struct Plane{
        const uint8_t* data;
        int bytes_per_row;
        int bytes;
    };

    BenchmarkVideoBuffer(QVideoFrameFormat format, std::vector<Plane> planes)
        : m_format(std::move(format))
        , m_planes(std::move(planes))
    {}

    virtual MapData map(QVideoFrame::MapMode) override{
        MapData ret;
        ret.planeCount = (int)m_planes.size();
        for (size_t i = 0; i < m_planes.size(); i++){
            ret.bytesPerLine[i] = m_planes[i].bytes_per_row;
            ret.data[i] = const_cast<uint8_t*>(m_planes[i].data);
            ret.dataSize[i] = m_planes[i].bytes;
        }
        return ret;
    }

    virtual QVideoFrameFormat format() const override{
        return m_format;
    }

private:
    QVideoFrameFormat m_format;
    std::vector<Plane> m_planes;
};

//  Wrap the benchmark's planes in a `QVideoFrame` that declares what `frame_to_ImageRGB32()`
//  would see from a real 4K capture card.
QVideoFrame make_benchmark_QVideoFrame(const BenchmarkFormat& format, const BenchmarkYUVFrame& frame){
    QVideoFrameFormat qformat(
        QSize((int)BENCHMARK_WIDTH, (int)BENCHMARK_HEIGHT),
        format_to_QPixelFormat(format)
    );
    qformat.setColorSpace(QVideoFrameFormat::ColorSpace_BT709);
    qformat.setColorRange(QVideoFrameFormat::ColorRange_Video);

    std::vector<BenchmarkVideoBuffer::Plane> planes;
    for (size_t i = 0; i < frame.plane_count(); i++){
        planes.push_back({
            frame.plane(i),
            (int)frame.bytes_per_row(i),
            (int)frame.plane_bytes(i),
        });
    }
    return QVideoFrame(std::make_unique<BenchmarkVideoBuffer>(qformat, std::move(planes)));
}



//  Convert `frame` into `dst` with one implementation's kernels, laid out exactly the
//  way `frame_to_ImageRGB32()` lays them out.
void convert_benchmark_frame(
    const YUVConversionImplementation& implementation,
    const BenchmarkFormat& format,
    const BenchmarkYUVFrame& frame,
    uint32_t* dst, size_t dst_bytes_per_row,
    const YUVCoefficients& coefficients
){
    switch (format){
    case BenchmarkFormat::YUYV:
        implementation.convert_YUY2(
            BENCHMARK_WIDTH, BENCHMARK_HEIGHT,
            frame.plane(0), frame.bytes_per_row(0),
            dst, dst_bytes_per_row,
            coefficients
        );
        return;
    case BenchmarkFormat::UYVY:
        implementation.convert_UYVY(
            BENCHMARK_WIDTH, BENCHMARK_HEIGHT,
            frame.plane(0), frame.bytes_per_row(0),
            dst, dst_bytes_per_row,
            coefficients
        );
        return;
    case BenchmarkFormat::YUV420P:
    case BenchmarkFormat::YV12:{
        //  YV12 is YUV420P with the two chroma planes swapped, like in `frame_to_ImageRGB32()`.
        const size_t u = format == BenchmarkFormat::YV12 ? 2 : 1;
        const size_t v = format == BenchmarkFormat::YV12 ? 1 : 2;
        implementation.convert_YUV420P(
            BENCHMARK_WIDTH, BENCHMARK_HEIGHT,
            frame.plane(0), frame.bytes_per_row(0),
            frame.plane(u), frame.bytes_per_row(u),
            frame.plane(v), frame.bytes_per_row(v),
            dst, dst_bytes_per_row,
            coefficients
        );
        return;
    }
    case BenchmarkFormat::NV12:
    case BenchmarkFormat::NV21:
        implementation.convert_NV12(
            BENCHMARK_WIDTH, BENCHMARK_HEIGHT,
            frame.plane(0), frame.bytes_per_row(0),
            frame.plane(1), frame.bytes_per_row(1),
            format == BenchmarkFormat::NV21,
            dst, dst_bytes_per_row,
            coefficients
        );
        return;
    }
}



//  What one benchmark measured: the mean and the best time of its timed conversions.
struct BenchmarkTiming{
    size_t iterations;
    double mean_ms;
    double best_ms;
};

//  Run `convert()` once per iteration, skipping the first `BENCHMARK_WARMUP_ITERATIONS`,
//  and time each remaining call with `std::chrono::steady_clock()`. `convert()` must be
//  single-threaded: the kernels are, and `toImage()` converts on its caller's thread
//  when there is no rendering backend, which there is not in a unit test.
template<typename Convert>
BenchmarkTiming time_conversions(Convert&& convert){
    std::vector<double> times_ms;
    times_ms.reserve(BENCHMARK_ITERATIONS);
    for (size_t i = 0; i < BENCHMARK_WARMUP_ITERATIONS + BENCHMARK_ITERATIONS; i++){
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        convert();
        const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        if (i >= BENCHMARK_WARMUP_ITERATIONS){
            times_ms.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count() / 1e6
            );
        }
    }
    BenchmarkTiming timing;
    timing.iterations = times_ms.size();
    timing.mean_ms = std::accumulate(times_ms.begin(), times_ms.end(), 0.0) / (double)times_ms.size();
    timing.best_ms = *std::min_element(times_ms.begin(), times_ms.end());
    return timing;
}

std::string timing_to_string(const BenchmarkTiming& timing){
    return std::format(
        "{:.1f} ms/frame mean over {} frames, {:.1f} ms/frame best",
        timing.mean_ms, timing.iterations, timing.best_ms
    );
}



//  Benchmark one implementation of the kernels on one format.
class Benchmark_YUVConversion : public UnitTest{
public:
    Benchmark_YUVConversion(const YUVConversionImplementation& implementation, BenchmarkFormat format)
        : UnitTest("Kernels::YUVConversion Benchmark - " + implementation.name + " - " + get_format_name(format))
        , m_implementation(implementation)
        , m_format(format)
    {
        m_threads = BENCHMARK_ISOLATION_THREADS;
    }

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        BenchmarkYUVFrame frame(m_format);
        frame.fill_random();

        const BenchmarkTiming timing = time_conversions([&]{
            //  Take the output the way `frame_to_ImageRGB32()` does: from the frame
            //  buffer cache, which reuses one block across frames of the same
            //  resolution. The image goes back to the pool when this lambda returns.
            ImageRGB32 image = VideoFrameBufferCache::instance().make(
                Resolution(BENCHMARK_WIDTH, BENCHMARK_HEIGHT)
            );
            const size_t dst_bytes_per_row = image.bytes_per_row();

            convert_benchmark_frame(
                m_implementation, m_format, frame,
                image.data(), dst_bytes_per_row,
                BENCHMARK_COEFFICIENTS
            );
            //  Keep the conversion from being optimized away if a future build turns
            //  on link-time optimization.
            m_sink += image.data()[BENCHMARK_WIDTH * BENCHMARK_HEIGHT / 2];
        });

        logger.log(std::format(
            "{}: 3840x2160 {} -> RGB32, one thread: {}",
            name(), get_format_name(m_format),
            timing_to_string(timing)
        ), COLOR_DARKGREEN);
        return true;
    }

private:
    YUVConversionImplementation m_implementation;
    BenchmarkFormat m_format;
    mutable uint64_t m_sink = 0;
};

//  Benchmark Qt's own `QVideoFrame::toImage()` on one format, as the baseline.
class Benchmark_QVideoFrameToImage : public UnitTest{
public:
    Benchmark_QVideoFrameToImage(BenchmarkFormat format)
        : UnitTest("Kernels::YUVConversion Benchmark - Qt toImage() - " + get_format_name(format))
        , m_format(format)
    {
        m_threads = BENCHMARK_ISOLATION_THREADS;
    }

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        BenchmarkYUVFrame frame(m_format);
        frame.fill_random();

        //  Build every frame before the timing starts, the way a capture feeds frames
        //  in. The lambda must not build them itself even though each conversion needs
        //  a frame that has not been converted before: `toImage()` caches its result
        //  in the frame, and converting a frame it already converted takes ~0 ms.
        std::vector<QVideoFrame> frames;
        frames.reserve(BENCHMARK_WARMUP_ITERATIONS + BENCHMARK_ITERATIONS);
        for (size_t i = 0; i < BENCHMARK_WARMUP_ITERATIONS + BENCHMARK_ITERATIONS; i++){
            frames.push_back(make_benchmark_QVideoFrame(m_format, frame));
        }

        size_t next_frame = 0;
        const BenchmarkTiming timing = time_conversions([&]{
            //  `toImage()` allocates its QImage for every frame, the way
            //  `frame_to_ImageRGB32()` allocates its output.
            const QImage image = frames[next_frame++].toImage();
            //  Keep the conversion from being optimized away.
            m_sink += image.isNull();
        });

        logger.log(std::format(
            "{}: 3840x2160 {} -> QImage via QVideoFrame::toImage(), one thread: {}",
            name(), get_format_name(m_format),
            timing_to_string(timing)
        ), COLOR_DARKGREEN);
        return true;
    }

private:
    BenchmarkFormat m_format;
    mutable uint64_t m_sink = 0;
};



//  Given the suffix of an implementation, return its `YUVConversionImplementation`.
#define PA_MAKE_YUV_IMPLEMENTATION(suffix) \
    YUVConversionImplementation{ \
        #suffix, \
        convert_YUY2_to_RGB32_##suffix, \
        convert_UYVY_to_RGB32_##suffix, \
        convert_YUV420P_to_RGB32_##suffix, \
        convert_NV12_to_RGB32_##suffix, \
    }


}



void add_tests_YUVConversion_Benchmark(UnitTestDatabase& database){
    std::vector<YUVConversionImplementation> implementations{
        PA_MAKE_YUV_IMPLEMENTATION(Default),
    };
#ifdef PA_AutoDispatch_x64_08_Nehalem
    if (CPU_CAPABILITY_CURRENT.OK_08_Nehalem){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(x64_SSE41));
    }
#endif
#ifdef PA_AutoDispatch_x64_13_Haswell
    if (CPU_CAPABILITY_CURRENT.OK_13_Haswell){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(x64_AVX2));
    }
#endif
#ifdef PA_AutoDispatch_x64_19_IceLake
    if (CPU_CAPABILITY_CURRENT.OK_19_IceLake){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(x64_AVX512VBMI));
    }
#endif
#ifdef PA_AutoDispatch_arm64_13_NEON
    if (CPU_CAPABILITY_CURRENT.OK_13_NEON){
        implementations.push_back(PA_MAKE_YUV_IMPLEMENTATION(arm64_NEON));
    }
#endif

    for (const YUVConversionImplementation& implementation : implementations){
        for (BenchmarkFormat format : ALL_BENCHMARK_FORMATS){
            database.add<Benchmark_YUVConversion>(implementation, format);
        }
    }
    for (BenchmarkFormat format : ALL_BENCHMARK_FORMATS){
        database.add<Benchmark_QVideoFrameToImage>(format);
    }
}

#undef PA_MAKE_YUV_IMPLEMENTATION



}
}
