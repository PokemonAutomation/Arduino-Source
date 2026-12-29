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
#include <QRhiWidget>
#include "Common/Cpp/LifetimeSanitizer.h"
#include "Common/Cpp/Concurrency/Mutex.h"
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
    void upload_plane(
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

    //  What the last uploaded frame needs to be drawn again. The frame itself is
    //  not kept: the upload copies the pixels, and holding a mapped frame would
    //  keep a buffer out of the camera's capture pool.
    VideoShaderYUV m_yuv{};
    int m_layout = -1;
    int m_width = 0;
    int m_height = 0;

    //  Staging buffers the planes are copied into before upload, so that the
    //  per-frame upload does not allocate. See upload_plane(). Two sets,
    //  alternating per frame; a frame uploads at most 2 planes (luma and
    //  chroma, or just the converted image).
    static const int STAGE_PLANE_COUNT = 2;
    QByteArray m_stage[2][STAGE_PLANE_COUNT];
    int m_stage_plane = 0;
    bool m_stage_alternation = false;

    bool m_logged_fallback = false;
    bool m_logged_pipeline_failure = false;

    LifetimeSanitizer m_sanitizer;
};


}
#endif
#endif
