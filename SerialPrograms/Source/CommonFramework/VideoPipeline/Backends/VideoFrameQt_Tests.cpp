/*  Video Frame Qt Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <format>
#include <memory>
#include <string>
#include <QVideoFrameFormat>
#include "CommonFramework/VideoPipeline/YUVFrameConversion.h"
#include "VideoFrameQt.h"
#include "VideoFrameQt_Tests.h"

namespace PokemonAutomation{
namespace{


constexpr int WIDTH = 8;
constexpr int HEIGHT = 4;

//  Return a frame of the format with every byte set by "fill(plane, byte index)".
//  Return an invalid frame if it can't be mapped.
template <typename Fill>
QVideoFrame make_frame(QVideoFrameFormat::PixelFormat format, Fill&& fill){
    QVideoFrame frame(QVideoFrameFormat(QSize(WIDTH, HEIGHT), format));
    if (!frame.map(QVideoFrame::WriteOnly)){
        return QVideoFrame();
    }
    for (int plane = 0; plane < frame.planeCount(); plane++){
        for (int row = 0; row < frame.height(); row++){
            for (int c = 0; c < frame.bytesPerLine(plane); c++){
                frame.bits(plane)[row * frame.bytesPerLine(plane) + c] = fill(plane, row, c);
            }
        }
    }
    frame.unmap();
    return frame;
}


class NonQtFrame : public VideoFrame{
public:
    NonQtFrame()
        : VideoFrame(current_time())
    {}
    virtual ImageRGB32 to_ImageRGB32(bool) const override{
        return ImageRGB32();
    }
};


UnitTestResult test_YUV(){
    //  A different byte at every position, so that the wrong stride or order shows.
    auto fill = [](int, int row, int c){
        return (uint8_t)(row * 53 + c * 29 + 11);
    };
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_YUYV, fill);
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    std::shared_ptr<const VideoFrame> frame = std::make_shared<QtVideoFrame>(current_time(), source);

    QVideoFrame mapped = source;
    if (!mapped.map(QVideoFrame::ReadOnly)){
        return std::string("Unable to map the QVideoFrame.");
    }
    YUVFrameView view;
    view.pixel_format = FramePixelFormat::YUYV;
    view.width = WIDTH;
    view.height = HEIGHT;
    view.planes[0] = {mapped.bits(0), (size_t)mapped.bytesPerLine(0)};
    ImageRGB32 expected = convert_YUV_frame_to_ImageRGB32(view, false);
    mapped.unmap();

    ImageRGB32 image = frame->to_ImageRGB32(false);
    if (!image || image.width() != (size_t)WIDTH || image.height() != (size_t)HEIGHT){
        return std::string("Wrong size or empty image.");
    }
    for (size_t y = 0; y < (size_t)HEIGHT; y++){
        for (size_t x = 0; x < (size_t)WIDTH; x++){
            if (image.pixel(x, y) != expected.pixel(x, y)){
                return std::format("Pixel ({}, {}) differs from the kernel conversion.", x, y);
            }
        }
    }
    return true;
}

UnitTestResult test_fallback(){
    //  Bytes in memory order: B, G, R, A.
    const uint8_t bytes[4] = {120, 60, 200, 255};
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_BGRA8888, [&](int, int, int c){
        return bytes[c % 4];
    });
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    QtVideoFrame frame(current_time(), source);

    //  The kernels don't handle this format. Qt does.
    if (frame_to_ImageRGB32(source, false)){
        return std::string("The kernels converted a BGRA frame.");
    }
    const VideoFrame& base = frame;
    ImageRGB32 image = base.to_ImageRGB32(false);
    if (!image || image.width() != (size_t)WIDTH || image.height() != (size_t)HEIGHT){
        return std::string("Wrong size or empty image.");
    }
    for (size_t y = 0; y < (size_t)HEIGHT; y++){
        for (size_t x = 0; x < (size_t)WIDTH; x++){
            const uint32_t pixel = image.pixel(x, y);
            if ((pixel & 0xffffff) != ((200u << 16) | (60u << 8) | 120u)){
                return std::format("Pixel ({}, {}) is 0x{:08x}.", x, y, pixel);
            }
        }
    }
    return true;
}

UnitTestResult test_to_QVideoFrame(){
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_YUYV, [](int, int, int){
        return (uint8_t)0;
    });
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    QtVideoFrame qt_frame(current_time(), source);
    const QVideoFrame* result = to_QVideoFrame(qt_frame);
    if (result != &qt_frame.frame){
        return std::string("Didn't return the wrapped frame of a QtVideoFrame.");
    }

    NonQtFrame other;
    if (to_QVideoFrame(other) != nullptr){
        return std::string("Returned a frame for a non-Qt frame.");
    }
    return true;
}

UnitTestResult test_duplicate_filter(){
    QVideoFrameDuplicateFilter filter;
    auto frame_at = [](qint64 start_time){
        QVideoFrame frame(QVideoFrameFormat(QSize(WIDTH, HEIGHT), QVideoFrameFormat::Format_YUYV));
        frame.setStartTime(start_time);
        return frame;
    };

    //  Frames without a start time are never duplicates.
    if (!filter.accept(frame_at(-1)) || !filter.accept(frame_at(-1))){
        return std::string("Rejected a frame without a start time.");
    }
    if (!filter.accept(frame_at(100))){
        return std::string("Rejected the first frame.");
    }
    if (filter.accept(frame_at(100))){
        return std::string("Accepted a frame with the same start time.");
    }
    if (filter.accept(frame_at(50))){
        return std::string("Accepted a frame older than the last one.");
    }
    if (!filter.accept(frame_at(101))){
        return std::string("Rejected a newer frame.");
    }
    return true;
}


class Test_VideoFrameQt : public UnitTest{
public:
    using Function = UnitTestResult (*)();

    Test_VideoFrameQt(const char* name, Function function)
        : UnitTest(std::string("VideoPipeline::VideoFrameQt - ") + name)
        , m_function(function)
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        return m_function();
    }

private:
    Function m_function;
};


}


void add_tests_VideoFrameQt(UnitTestDatabase& database){
    database.add<Test_VideoFrameQt>("YUV frame", &test_YUV);
    database.add<Test_VideoFrameQt>("Qt fallback", &test_fallback);
    database.add<Test_VideoFrameQt>("to_QVideoFrame()", &test_to_QVideoFrame);
    database.add<Test_VideoFrameQt>("duplicate filter", &test_duplicate_filter);
}



}
