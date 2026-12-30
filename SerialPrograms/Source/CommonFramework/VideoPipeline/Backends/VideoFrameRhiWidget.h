/*  Video Frame RHI Widget
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      Draws VideoFrames on the GPU with QRhi (Vulkan, OpenGL, D3D, Metal). YUV
 *      frames are uploaded as-is and converted in the fragment shader with the
 *      same coefficients as the CPU kernels. Needs Qt 6.7.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoFrameRhiWidget_H
#define PokemonAutomation_VideoPipeline_VideoFrameRhiWidget_H

#include <QtGlobal>

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)

#include <memory>
#include <atomic>
#include <array>
#include <QRhiWidget>
#include "Common/Cpp/LifetimeSanitizer.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "CommonFramework/Tools/StatAccumulator.h"
#include "CommonFramework/VideoPipeline/VideoFrame.h"
#include "VideoFrameRhiUniforms.h"

class QRhi;
class QRhiBuffer;
class QRhiTexture;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiGraphicsPipeline;
class QRhiResourceUpdateBatch;

namespace PokemonAutomation{


class VideoFrameRhiWidget : public QRhiWidget{
public:
    ~VideoFrameRhiWidget();
    VideoFrameRhiWidget(QWidget* parent);

    //  Thread-safe.
    void set_frame(std::shared_ptr<const VideoFrame> frame);

protected:
    //  Called on the GUI thread after a new frame is drawn.
    virtual void on_frame_rendered(){}

private:
    virtual void initialize(QRhiCommandBuffer* cb) override;
    virtual void render(QRhiCommandBuffer* cb) override;
    virtual void releaseResources() override;

    bool upload_frame(QRhiResourceUpdateBatch* updates);
    bool upload_plane(
        QRhiResourceUpdateBatch* updates, QRhiTexture* texture,
        const void* data, size_t source_bytes_per_row, int rows
    );
    void update_bindings();
    void log_pipeline_failure(const char* message);

private:
    Mutex m_lock;
    std::shared_ptr<const VideoFrame> m_pending;
    std::atomic<bool> m_update_queued;

    QRhi* m_rhi = nullptr;
    std::unique_ptr<QRhiBuffer> m_vertices;
    std::unique_ptr<QRhiBuffer> m_uniforms;
    std::unique_ptr<QRhiSampler> m_sampler;
    std::unique_ptr<QRhiTexture> m_texture;
    std::unique_ptr<QRhiTexture> m_texture_uv;
    std::unique_ptr<QRhiShaderResourceBindings> m_bindings;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    bool m_vertices_uploaded = false;

    //  The last upload's source. Qt reads it after upload_plane() returns, so it
    //  is held until the next frame, which keeps one frame mapped.
    std::shared_ptr<const VideoFrame> m_uploaded_frame;
    std::unique_ptr<MappedYUVFrame> m_uploaded_mapping;
    ImageRGB32 m_uploaded_image;

    //  What the last uploaded frame needs to be drawn again.
    VideoShaderYUV m_yuv{};
    int m_layout = -1;
    int m_width = 0;
    int m_height = 0;

    //  Staging buffers for planes whose rows are padded, so that removing the
    //  padding does not allocate per frame. See upload_plane(). Two sets,
    //  alternating per frame; a frame uploads at most 2 planes (luma and
    //  chroma, or just the converted image).
    static const int STAGE_PLANE_COUNT = 2;
    QByteArray m_stage[2][STAGE_PLANE_COUNT];
    int m_stage_plane = 0;
    bool m_stage_alternation = false;

    bool m_logged_fallback = false;
    bool m_logged_pipeline_failure = false;

    //  Diagnostics: where the GUI thread's per-frame time goes, so a display
    //  FPS drop can be told apart from a render() that is simply slow. The
    //  interval is between render() calls, however they are triggered.
    PeriodicStatsReporterI32 m_stats_render;
    PeriodicStatsReporterI32 m_stats_upload;
    PeriodicStatsReporterI32 m_stats_latency;
    PeriodicStatsReporterI32 m_stats_interval;
    //  When the capture thread last handed a frame over, in steady microseconds.
    std::atomic<uint64_t> m_handed_off_us{0};
    uint64_t m_last_render_end_us = 0;
    //  Frames that arrived while another frame had not been rendered yet, and
    //  were therefore overwritten. Every one of these is a dropped display frame.
    std::atomic<uint32_t> m_overwritten{0};
    uint32_t m_overwritten_reported = 0;
    WallClock m_last_overwrite_report;
    bool m_logged_swap_interval = false;
    //  Histogram of the render() intervals in 2 ms buckets, bucket 32 being
    //  "64 ms and up", logged with the overwritten-frame count every 2 s.
    static constexpr int INTERVAL_BUCKETS = 33;
    std::array<uint32_t, INTERVAL_BUCKETS> m_interval_histogram{};

    LifetimeSanitizer m_sanitizer;
};


}
#endif
#endif
