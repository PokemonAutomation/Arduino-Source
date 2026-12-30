/*  Video Frame RHI Widget
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "VideoFrameRhiWidget.h"

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)

#include <string.h>
#include <chrono>
#include <QFile>
#include <QWindow>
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
//  The probe runs once per process, during the first widget's construction, on the
//  GUI thread: it initializes the Vulkan driver, enumerates devices, and creates
//  and destroys a QVulkanInstance and a QRhi before QRhiWidget creates its own.
//  On some drivers that is a noticeable one-time startup cost; accepted for the
//  check it buys.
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

//  Monotonic microseconds, for the diagnostics only.
uint64_t now_us(){
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();
}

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

}



VideoFrameRhiWidget::~VideoFrameRhiWidget() = default;
VideoFrameRhiWidget::VideoFrameRhiWidget(QWidget* parent)
    : QRhiWidget(parent)
    , m_update_queued(false)
    , m_stats_render("VideoFrameRhiWidget::render()", "ms", 1000, std::chrono::milliseconds(2000))
    , m_stats_upload("VideoFrameRhiWidget::upload_frame()", "ms", 1000, std::chrono::milliseconds(2000))
    , m_stats_latency("VideoFrameRhiWidget: capture to display", "ms", 1000, std::chrono::milliseconds(2000))
    , m_stats_interval("VideoFrameRhiWidget::render() interval", "ms", 1000, std::chrono::milliseconds(2000))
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
        if (m_pending){
            m_overwritten.fetch_add(1, std::memory_order_relaxed);
        }
        m_pending = std::move(frame);
    }
    m_handed_off_us.store(now_us(), std::memory_order_release);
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
    m_uploaded_mapping.reset();
    m_uploaded_frame.reset();
    m_uploaded_image = ImageRGB32();
    m_yuv = VideoShaderYUV{};
    m_layout = -1;
    m_rhi = nullptr;
}

void VideoFrameRhiWidget::initialize(QRhiCommandBuffer*){
    if (!m_logged_swap_interval && window()){
        m_logged_swap_interval = true;
        QWindow* handle = window()->windowHandle();
        if (handle){
            global_logger_tagged().log(
                "VideoFrameRhiWidget: the window's requested swap interval = "
                    + std::to_string(handle->requestedFormat().swapInterval())
            );
        }
    }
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

    //  Stage this frame's planes into the other set of buffers than the last
    //  frame's, so a write never finds the buffer still referenced by an older
    //  update batch (see upload_plane()).
    m_stage_alternation = !m_stage_alternation;
    m_stage_plane = 0;
    bool viewed = false;
    if (mapped){
        const YUVFramePlane* planes = mapped->view().planes;
        viewed |= upload_plane(updates, m_texture.get(), planes[0].data, planes[0].bytes_per_row, height);
        if (texture_format == QRhiTexture::R8){
            viewed |= upload_plane(updates, m_texture_uv.get(), planes[1].data, planes[1].bytes_per_row, height / 2);
        }
    }else{
        viewed |= upload_plane(updates, m_texture.get(), image.data(), image.bytes_per_row(), height);
    }

    //  The last frame's upload has executed by now, so its pixels can go. Of
    //  this frame, hold only what Qt has yet to read.
    if (!viewed){
        mapped.reset();
        image = ImageRGB32();
    }
    if (!mapped){
        frame.reset();
    }
    m_uploaded_mapping = std::move(mapped);
    m_uploaded_frame = std::move(frame);
    m_uploaded_image = std::move(image);
    return true;
}


//  A plane with unpadded rows is not copied: Qt reads "data" itself, and this
//  returns true. The caller then keeps "data" valid until the next upload.
//  Padded rows are packed into a reused staging buffer, since OpenGL ES 2
//  cannot upload with a row stride. upload_frame() alternates
//  "m_stage_alternation" and resets "m_stage_plane" for each new frame.
//      The staging description only takes a reference to its buffer, which Qt
//      releases when the batch executes; on OpenGL the command buffer holds it
//      until the frame's commands execute (per the review of #2051). What was
//      measured with Qt 6.10's Null backend over 300 frames is the property
//      this relies on: writing where the upload happens never detached the
//      buffer, i.e. one set would suffice. The second set is kept so that no
//      write can ever find the buffer referenced, whatever a future Qt does
//      with batches: a COW detach would silently reallocate every frame.
//      The buffers live as long as the widget: about 8 MiB at 1080p YUYV, and
//      they only grow with the resolution, never shrink.
bool VideoFrameRhiWidget::upload_plane(
    QRhiResourceUpdateBatch* updates, QRhiTexture* texture,
    const void* data, size_t source_bytes_per_row, int rows
){
    size_t texel_bytes;
    switch (texture->format()){
    case QRhiTexture::RGBA8:
        texel_bytes = 4;
        break;
    case QRhiTexture::R8:
        texel_bytes = 1;
        break;
    case QRhiTexture::RG8:
        texel_bytes = 2;
        break;
    default:
        Q_UNREACHABLE();
    }
    const size_t row_bytes = (size_t)texture->pixelSize().width() * texel_bytes;
    const size_t bytes = row_bytes * (size_t)rows;

    const bool view = source_bytes_per_row == row_bytes;
    QByteArray upload;
    if (view){
        upload = QByteArray::fromRawData(static_cast<const char*>(data), (qsizetype)bytes);
    }else{
        QByteArray& buffer = m_stage[m_stage_alternation ? 1 : 0][m_stage_plane++];
        //  No allocation while the buffer is big enough and nothing else references
        //  it, which the alternation guarantees. It only reallocates when the
        //  resolution grows.
        buffer.resize((int)bytes);
        uint8_t* dst = reinterpret_cast<uint8_t*>(buffer.data());
        const uint8_t* src = reinterpret_cast<const uint8_t*>(data);
        for (int r = 0; r < rows; r++){
            memcpy(dst, src, row_bytes);
            dst += row_bytes;
            src += source_bytes_per_row;
        }
        upload = buffer;
    }

    QRhiTextureSubresourceUploadDescription description(upload);
    description.setDataStride((quint32)row_bytes);
    updates->uploadTexture(texture, QRhiTextureUploadEntry(0, 0, description));
    return view;
}

void VideoFrameRhiWidget::render(QRhiCommandBuffer* cb){
    const uint64_t t0 = now_us();
    if (!m_pipeline){
        return;
    }

    QRhiResourceUpdateBatch* updates = m_rhi->nextResourceUpdateBatch();
    if (!m_vertices_uploaded){
        updates->uploadStaticBuffer(m_vertices.get(), VERTICES);
        m_vertices_uploaded = true;
    }
    const uint64_t t1 = now_us();
    const bool new_frame = upload_frame(updates);
    const uint64_t t2 = now_us();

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

    const uint64_t t3 = now_us();
    Logger& logger = global_logger_tagged();
    if (new_frame){
        const uint64_t handed = m_handed_off_us.load(std::memory_order_acquire);
        if (handed != 0){
            m_stats_latency.report_data(logger, (uint32_t)(t3 - handed));
        }
        on_frame_rendered();
    }
    m_stats_render.report_data(logger, (uint32_t)(t3 - t0));
    m_stats_upload.report_data(logger, (uint32_t)(t2 - t1));
    if (m_last_render_end_us != 0){
        const uint32_t interval_us = (uint32_t)(t3 - m_last_render_end_us);
        m_stats_interval.report_data(logger, interval_us);
        const int bucket = (int)(interval_us / 2000);
        ++m_interval_histogram[bucket < INTERVAL_BUCKETS ? bucket : INTERVAL_BUCKETS - 1];
    }
    m_last_render_end_us = t3;

    const WallClock now = current_time();
    if (m_last_overwrite_report + std::chrono::milliseconds(2000) <= now){
        const uint32_t overwritten = m_overwritten.exchange(0, std::memory_order_relaxed);
        std::string histogram;
        for (int b = 0; b < INTERVAL_BUCKETS; b++){
            if (m_interval_histogram[b] != 0){
                histogram += " [" + std::to_string(b * 2) + (b == INTERVAL_BUCKETS - 1 ? "+" : "-")
                    + std::to_string((b + 1) * 2) + "ms):" + std::to_string(m_interval_histogram[b]);
                m_interval_histogram[b] = 0;
            }
        }
        global_logger_tagged().log(
            "VideoFrameRhiWidget: last 2 s - frames overwritten before rendered = "
                + std::to_string(overwritten) + ", render() intervals:" + histogram
        );
        m_last_overwrite_report = now;
    }
}


}
#endif
