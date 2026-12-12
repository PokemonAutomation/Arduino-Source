/*  Video Frame RHI Widget
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "VideoFrameRhiWidget.h"

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)

#include <string.h>
#include <QFile>
#include <rhi/qrhi.h>
#if defined(__linux__) && QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
#define PA_RHI_PREFER_VULKAN
#include <memory>
#include <QGuiApplication>
#include <QVulkanInstance>
#include <rhi/qrhi_platform.h>
#endif
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "VideoFrameRhiUniforms.h"

namespace PokemonAutomation{


namespace{

struct Uniforms{
    float mvp[16];
    float luma[4];
    float chroma[4];
    float frame[4];
};

//  Triangle strip. x, y, u, v
const float VERTICES[] = {
    -1, -1,     0, 1,
     1, -1,     1, 1,
    -1,  1,     0, 0,
     1,  1,     1, 0,
};

#ifdef PA_RHI_PREFER_VULKAN
//  OpenGL on NVIDIA's Wayland driver leaks memory with every frame; Vulkan does not.
bool use_vulkan(){
    static const bool use = []{
        if (!QGuiApplication::platformName().startsWith("wayland")){
            return false;
        }
        QVulkanInstance instance;
        if (!instance.create()){
            return false;
        }
        QRhiVulkanInitParams params;
        params.inst = &instance;
        std::unique_ptr<QRhi> rhi(QRhi::create(QRhi::Vulkan, &params));
        const bool nvidia = rhi && rhi->driverInfo().vendorId == 0x10de;
        if (nvidia){
            global_logger_tagged().log("VideoFrameRhiWidget: NVIDIA on Wayland. Using Vulkan.");
        }
        return nvidia;
    }();
    return use;
}
#endif

QShader load_shader(const char* path){
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        return QShader();
    }
    return QShader::fromSerialized(file.readAll());
}

//  Must match "frame.z" in VideoFrame.frag. BGRA is a frame converted on the CPU.
enum Layout{
    LAYOUT_BGRA = 0,
    LAYOUT_YUYV = 1,
    LAYOUT_UYVY = 2,
    LAYOUT_NV12 = 3,
    LAYOUT_NV21 = 4,
    LAYOUT_UNSUPPORTED = -1,
};
Layout shader_layout(FramePixelFormat pixel_format){
    switch (pixel_format){
    case FramePixelFormat::YUYV:
        return LAYOUT_YUYV;
    case FramePixelFormat::UYVY:
        return LAYOUT_UYVY;
    case FramePixelFormat::NV12:
        return LAYOUT_NV12;
    case FramePixelFormat::NV21:
        return LAYOUT_NV21;
    default:
        return LAYOUT_UNSUPPORTED;
    }
}

void upload_plane(
    QRhiResourceUpdateBatch* updates, QRhiTexture* texture,
    const void* data, size_t bytes_per_row, int rows
){
    //  This copies the bytes, so "data" only needs to live until this returns.
    QRhiTextureSubresourceUploadDescription description(
        data, (quint32)(bytes_per_row * rows)
    );
    description.setDataStride((quint32)bytes_per_row);
    updates->uploadTexture(texture, QRhiTextureUploadEntry(0, 0, description));
}

}



VideoFrameRhiWidget::~VideoFrameRhiWidget() = default;
VideoFrameRhiWidget::VideoFrameRhiWidget(QWidget* parent)
    : QRhiWidget(parent)
    , m_update_queued(false)
    , m_sanitizer("VideoFrameRhiWidget")
{
    this->setMinimumSize(80, 45);
#ifdef PA_RHI_PREFER_VULKAN
    if (use_vulkan()){
        this->setApi(QRhiWidget::Api::Vulkan);
    }
#endif
    connect(this, &QRhiWidget::renderFailed, this, []{
        global_logger_tagged().log("VideoFrameRhiWidget: GPU rendering failed.", COLOR_RED);
    });
}

void VideoFrameRhiWidget::set_frame(std::shared_ptr<const VideoFrame> frame){
    auto scope_check = m_sanitizer.check_scope();
    {
        std::lock_guard<Mutex> lg(m_lock);
        m_pending = std::move(frame);
    }
    if (m_update_queued.exchange(true, std::memory_order_acq_rel)){
        return;
    }
    QMetaObject::invokeMethod(this, [this]{
        m_update_queued.store(false, std::memory_order_release);
        this->update();
    }, Qt::QueuedConnection);
}

void VideoFrameRhiWidget::releaseResources(){
    m_pipeline.reset();
    m_bindings.reset();
    m_texture_uv.reset();
    m_texture.reset();
    m_sampler.reset();
    m_uniforms.reset();
    m_vertices.reset();
    m_vertices_uploaded = false;
    m_yuv = VideoShaderYUV{};
    m_layout = -1;
    m_rhi = nullptr;
}

void VideoFrameRhiWidget::initialize(QRhiCommandBuffer*){
    if (m_rhi != rhi()){
        releaseResources();
        m_rhi = rhi();
    }
    if (m_pipeline){
        return;
    }

    m_vertices.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(VERTICES)));
    m_vertices->create();
    m_uniforms.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Uniforms)));
    m_uniforms->create();
    //  Nearest: the shader filters, since packed YUV can't be sampled bilinearly.
    m_sampler.reset(m_rhi->newSampler(
        QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None,
        QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge
    ));
    m_sampler->create();

    //  Placeholders until the first frame. They are created without data, so
    //  their contents are undefined, but nothing draws before a frame is uploaded.
    m_texture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    m_texture->create();
    m_texture_uv.reset(m_rhi->newTexture(QRhiTexture::RG8, QSize(1, 1)));
    m_texture_uv->create();

    m_bindings.reset(m_rhi->newShaderResourceBindings());
    update_bindings();

    const QShader vertex_shader = load_shader(":/VideoShaders/VideoFrame.vert.qsb");
    const QShader fragment_shader = load_shader(":/VideoShaders/VideoFrame.frag.qsb");
    if (!vertex_shader.isValid() || !fragment_shader.isValid()){
        log_pipeline_failure("Failed to load the shaders.");
        return;
    }

    m_pipeline.reset(m_rhi->newGraphicsPipeline());
    m_pipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    m_pipeline->setShaderStages({
        {QRhiShaderStage::Vertex, vertex_shader},
        {QRhiShaderStage::Fragment, fragment_shader},
    });
    QRhiVertexInputLayout layout;
    layout.setBindings({{4 * sizeof(float)}});
    layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float4, 0}});
    m_pipeline->setVertexInputLayout(layout);
    m_pipeline->setShaderResourceBindings(m_bindings.get());
    m_pipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    if (!m_pipeline->create()){
        m_pipeline.reset();
        log_pipeline_failure("Failed to create the pipeline.");
    }
}

//  "render()" draws nothing without a pipeline. Log once, since "initialize()"
//  runs again after every resource release.
void VideoFrameRhiWidget::log_pipeline_failure(const char* message){
    if (m_logged_pipeline_failure){
        return;
    }
    m_logged_pipeline_failure = true;
    global_logger_tagged().log(std::string("VideoFrameRhiWidget: ") + message, COLOR_RED);
}

void VideoFrameRhiWidget::update_bindings(){
    m_bindings->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
            m_uniforms.get()
        ),
        QRhiShaderResourceBinding::sampledTexture(
            1, QRhiShaderResourceBinding::FragmentStage, m_texture.get(), m_sampler.get()
        ),
        QRhiShaderResourceBinding::sampledTexture(
            2, QRhiShaderResourceBinding::FragmentStage, m_texture_uv.get(), m_sampler.get()
        ),
    });
    m_bindings->create();
}

bool VideoFrameRhiWidget::upload_frame(QRhiResourceUpdateBatch* updates){
    std::shared_ptr<const VideoFrame> frame;
    {
        std::lock_guard<Mutex> lg(m_lock);
        frame = std::move(m_pending);
    }
    if (!frame){
        return false;
    }

    const bool force_full_range = GlobalSettings::instance().VIDEO_PIPELINE->FORCE_FULL_COLOR_RANGE;

    //  The mapping and the converted image only live in this function.
    std::unique_ptr<MappedYUVFrame> mapped = frame->map_YUV();
    Layout layout = mapped ? shader_layout(mapped->view().pixel_format) : LAYOUT_UNSUPPORTED;
    ImageRGB32 image;
    if (layout == LAYOUT_UNSUPPORTED){
        mapped.reset();
        image = frame->to_ImageRGB32(force_full_range);
        if (!image){
            return false;
        }
        if (!m_logged_fallback){
            m_logged_fallback = true;
            global_logger_tagged().log(
                "VideoFrameRhiWidget: Frame is not in a pixel format the shader supports. Converting on the CPU."
            );
        }
        layout = LAYOUT_BGRA;
    }

    const int width = mapped ? (int)mapped->view().width : (int)image.width();
    const int height = mapped ? (int)mapped->view().height : (int)image.height();
    m_layout = layout;
    m_width = width;
    m_height = height;
    if (mapped){
        m_yuv = to_shader_YUV(yuv_frame_coefficients(mapped->view(), force_full_range));
    }

    //  Packed 4:2:2 puts 2 pixels in each RGBA8 texel.
    QRhiTexture::Format texture_format = QRhiTexture::RGBA8;
    QSize texture_size(width, height);
    QSize texture_uv_size(1, 1);
    switch (layout){
    case LAYOUT_YUYV:
    case LAYOUT_UYVY:
        texture_size.setWidth(width / 2);
        break;
    case LAYOUT_NV12:
    case LAYOUT_NV21:
        texture_format = QRhiTexture::R8;
        texture_uv_size = QSize(width / 2, height / 2);
        break;
    default:
        break;
    }
    if (m_texture->pixelSize() != texture_size || m_texture->format() != texture_format ||
        m_texture_uv->pixelSize() != texture_uv_size
    ){
        m_texture.reset(m_rhi->newTexture(texture_format, texture_size));
        m_texture->create();
        m_texture_uv.reset(m_rhi->newTexture(QRhiTexture::RG8, texture_uv_size));
        m_texture_uv->create();
        update_bindings();
    }

    if (mapped){
        const YUVFramePlane* planes = mapped->view().planes;
        upload_plane(updates, m_texture.get(), planes[0].data, planes[0].bytes_per_row, height);
        if (texture_format == QRhiTexture::R8){
            upload_plane(updates, m_texture_uv.get(), planes[1].data, planes[1].bytes_per_row, height / 2);
        }
    }else{
        upload_plane(updates, m_texture.get(), image.data(), image.bytes_per_row(), height);
    }
    return true;
}

void VideoFrameRhiWidget::render(QRhiCommandBuffer* cb){
    if (!m_pipeline){
        return;
    }

    QRhiResourceUpdateBatch* updates = m_rhi->nextResourceUpdateBatch();
    if (!m_vertices_uploaded){
        updates->uploadStaticBuffer(m_vertices.get(), VERTICES);
        m_vertices_uploaded = true;
    }
    const bool new_frame = upload_frame(updates);

    Uniforms uniforms{};
    memcpy(uniforms.mvp, m_rhi->clipSpaceCorrMatrix().constData(), sizeof(uniforms.mvp));
    memcpy(uniforms.luma, m_yuv.luma, sizeof(m_yuv.luma));
    memcpy(uniforms.chroma, m_yuv.chroma, sizeof(m_yuv.chroma));
    uniforms.frame[0] = (float)m_width;
    uniforms.frame[1] = (float)m_height;
    uniforms.frame[2] = (float)m_layout;
    updates->updateDynamicBuffer(m_uniforms.get(), 0, sizeof(Uniforms), &uniforms);

    const QSize size = renderTarget()->pixelSize();
    cb->beginPass(renderTarget(), Qt::black, {1.0f, 0}, updates);
    if (m_layout >= 0){
        cb->setGraphicsPipeline(m_pipeline.get());
        cb->setViewport(QRhiViewport(0, 0, (float)size.width(), (float)size.height()));
        cb->setShaderResources();
        const QRhiCommandBuffer::VertexInput input(m_vertices.get(), 0);
        cb->setVertexInput(0, 1, &input);
        cb->draw(4);
    }
    cb->endPass();

    if (new_frame){
        on_frame_rendered();
    }
}


}
#endif
