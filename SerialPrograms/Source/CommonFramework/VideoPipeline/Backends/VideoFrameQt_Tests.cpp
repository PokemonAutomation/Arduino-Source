/*  Video Frame Qt Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <string.h>
#include <format>
#include <memory>
#include <string>
#include <vector>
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
        const int rows = frame.mappedBytes(plane) / frame.bytesPerLine(plane);
        for (int row = 0; row < rows; row++){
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
    virtual std::unique_ptr<MappedYUVFrame> map_YUV() const override{
        return nullptr;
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

//  The mapped planes equal the bytes of the frame, plane by plane.
bool planes_match(const QVideoFrame& source, const YUVFrameView& view, int planes, size_t rows[3]){
    QVideoFrame mapped = source;
    if (!mapped.map(QVideoFrame::ReadOnly)){
        return false;
    }
    bool match = true;
    for (int p = 0; p < planes; p++){
        if (view.planes[p].bytes_per_row != (size_t)mapped.bytesPerLine(p)){
            match = false;
            break;
        }
        if (memcmp(view.planes[p].data, mapped.bits(p), rows[p] * view.planes[p].bytes_per_row) != 0){
            match = false;
            break;
        }
    }
    mapped.unmap();
    return match;
}

UnitTestResult test_map_YUYV(){
    auto fill = [](int, int row, int c){
        return (uint8_t)(row * 53 + c * 29 + 11);
    };
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_YUYV, fill);
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    QVideoFrameFormat format = source.surfaceFormat();
    format.setColorSpace(QVideoFrameFormat::ColorSpace_BT709);
    format.setColorRange(QVideoFrameFormat::ColorRange_Full);
    QVideoFrame full(format);
    if (!full.map(QVideoFrame::WriteOnly)){
        return std::string("Unable to map the QVideoFrame.");
    }
    for (int row = 0; row < full.height(); row++){
        for (int c = 0; c < full.bytesPerLine(0); c++){
            full.bits(0)[row * full.bytesPerLine(0) + c] = fill(0, row, c);
        }
    }
    full.unmap();

    QtVideoFrame frame(current_time(), full);
    std::unique_ptr<MappedYUVFrame> mapped = frame.map_YUV();
    if (!mapped){
        return std::string("Unable to map a YUYV frame.");
    }
    const YUVFrameView& view = mapped->view();
    if (view.pixel_format != FramePixelFormat::YUYV){
        return std::string("Wrong pixel format.");
    }
    if (view.width != (size_t)WIDTH || view.height != (size_t)HEIGHT){
        return std::string("Wrong size.");
    }
    if (view.color_space != YUVFrameColorSpace::BT709){
        return std::string("Wrong color space.");
    }
    if (view.color_range != Kernels::YUVColorRange::Full){
        return std::string("Wrong color range.");
    }
    size_t rows[3] = {(size_t)HEIGHT, 0, 0};
    if (!planes_match(full, view, 1, rows)){
        return std::string("The plane differs from the frame's bytes.");
    }

    //  A view built from the raw bytes, not from the mapping.
    std::vector<uint8_t> raw;
    for (int row = 0; row < HEIGHT; row++){
        for (int c = 0; c < WIDTH * 2; c++){
            raw.push_back(fill(0, row, c));
        }
    }
    YUVFrameView expected_view;
    expected_view.pixel_format = FramePixelFormat::YUYV;
    expected_view.width = WIDTH;
    expected_view.height = HEIGHT;
    expected_view.planes[0] = {raw.data(), (size_t)WIDTH * 2};
    expected_view.color_space = YUVFrameColorSpace::BT709;
    expected_view.color_range = Kernels::YUVColorRange::Full;
    ImageRGB32 expected = convert_YUV_frame_to_ImageRGB32(expected_view, false);
    ImageRGB32 converted = convert_YUV_frame_to_ImageRGB32(view, false);
    if (!converted || !expected){
        return std::string("Empty image.");
    }
    for (size_t y = 0; y < (size_t)HEIGHT; y++){
        for (size_t x = 0; x < (size_t)WIDTH; x++){
            if (converted.pixel(x, y) != expected.pixel(x, y)){
                return std::format("Pixel ({}, {}) differs from the conversion of the raw bytes.", x, y);
            }
        }
    }
    return true;
}

UnitTestResult test_map_NV12(){
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_NV12, [](int plane, int row, int c){
        return (uint8_t)(plane * 100 + row * 53 + c * 29 + 11);
    });
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    QtVideoFrame frame(current_time(), source);
    std::unique_ptr<MappedYUVFrame> mapped = frame.map_YUV();
    if (!mapped){
        return std::string("Unable to map an NV12 frame.");
    }
    const YUVFrameView& view = mapped->view();
    if (view.pixel_format != FramePixelFormat::NV12){
        return std::string("Wrong pixel format.");
    }
    if (view.planes[0].data == nullptr || view.planes[1].data == nullptr || view.planes[0].data == view.planes[1].data){
        return std::string("Wrong planes.");
    }
    //  The chroma plane has half the rows.
    size_t rows[3] = {(size_t)HEIGHT, (size_t)HEIGHT / 2, 0};
    if (!planes_match(source, view, 2, rows)){
        return std::string("A plane differs from the frame's bytes.");
    }
    return true;
}

UnitTestResult test_map_non_YUV(){
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_BGRA8888, [](int, int, int){
        return (uint8_t)7;
    });
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    QtVideoFrame frame(current_time(), source);
    if (frame.map_YUV()){
        return std::string("Mapped a BGRA frame.");
    }
    NonQtFrame other;
    if (other.map_YUV()){
        return std::string("Mapped a frame that can't be.");
    }
    return true;
}

UnitTestResult test_map_outlives_frame(){
    auto fill = [](int, int row, int c){
        return (uint8_t)(row * 53 + c * 29 + 11);
    };
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_YUYV, fill);
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    //  Copies of a QVideoFrame share their mapping, so this sees the mapping's state.
    QVideoFrame probe = source;

    std::shared_ptr<const VideoFrame> frame = std::make_shared<QtVideoFrame>(current_time(), source);
    source = QVideoFrame();
    std::unique_ptr<MappedYUVFrame> mapped = frame->map_YUV();
    if (!mapped){
        return std::string("Unable to map a YUYV frame.");
    }
    if (!probe.isMapped()){
        return std::string("The frame isn't mapped while the mapping lives.");
    }
    if (probe.map(QVideoFrame::WriteOnly)){
        probe.unmap();
        return std::string("The frame could be mapped for writing while the mapping lives.");
    }

    frame.reset();
    const YUVFramePlane& plane = mapped->view().planes[0];
    for (int row = 0; row < HEIGHT; row++){
        for (int c = 0; c < WIDTH * 2; c++){
            if (plane.data[row * plane.bytes_per_row + c] != fill(0, row, c)){
                return std::format("Byte ({}, {}) changed after the frame was released.", row, c);
            }
        }
    }
    if (!probe.isMapped()){
        return std::string("The mapping ended when the frame was released.");
    }

    mapped.reset();
    if (probe.isMapped()){
        return std::string("The frame is still mapped after the mapping was destroyed.");
    }
    return true;
}

UnitTestResult test_failed_map_keeps_mapping(){
    //  A frame that isn't YUV isn't mapped. Failing to map it must leave alone the
    //  mapping that another reader holds on the same frame.
    QVideoFrame source = make_frame(QVideoFrameFormat::Format_BGRA8888, [](int, int, int){
        return (uint8_t)7;
    });
    if (!source.isValid()){
        return std::string("Unable to create a QVideoFrame.");
    }
    QVideoFrame probe = source;
    if (!probe.map(QVideoFrame::ReadOnly)){
        return std::string("Unable to map the QVideoFrame.");
    }
    QtVideoFrame frame(current_time(), source);
    if (frame.map_YUV()){
        probe.unmap();
        return std::string("Mapped a BGRA frame.");
    }
    const bool still_mapped = probe.isMapped();
    probe.unmap();
    if (!still_mapped){
        return std::string("Failing to map a frame unmapped another reader's mapping.");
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
    if (frame.map_YUV()){
        return std::string("Mapped a BGRA frame as YUV.");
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
    database.add<Test_VideoFrameQt>("map YUYV", &test_map_YUYV);
    database.add<Test_VideoFrameQt>("map NV12", &test_map_NV12);
    database.add<Test_VideoFrameQt>("map non-YUV", &test_map_non_YUV);
    database.add<Test_VideoFrameQt>("mapping outlives the frame", &test_map_outlives_frame);
    database.add<Test_VideoFrameQt>("failed map keeps another mapping", &test_failed_map_keeps_mapping);
    database.add<Test_VideoFrameQt>("Qt fallback", &test_fallback);
    database.add<Test_VideoFrameQt>("to_QVideoFrame()", &test_to_QVideoFrame);
    database.add<Test_VideoFrameQt>("duplicate filter", &test_duplicate_filter);
}



}
