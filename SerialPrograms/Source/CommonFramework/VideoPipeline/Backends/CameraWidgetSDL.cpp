/*  Camera Widget (SDL3)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CameraWidgetSDL.h"

#ifdef PA_SDL_CAMERA

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <utility>
#include <vector>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_timer.h>
#include "Common/Qt/Redispatch.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "CommonFramework/VideoPipeline/CameraMatching.h"
#include "CommonFramework/VideoPipeline/CopiedYUVFrame.h"
#include "CommonFramework/VideoPipeline/VideoPipelineOptions.h"
#include "SDLCameraFormat.h"
#include "SDLCameraRegistry.h"
#include "VideoSourceRhiDisplay.h"

namespace PokemonAutomation{
namespace CameraSDL{

namespace{


struct SDLCameras{
    std::vector<SDL_CameraID> ids;
    std::vector<CameraInfo> infos;
};

struct Choice{
    SDL_CameraSpec spec;
    SDLCameraFormat format;
};

//  The cameras SDL has now. The camera subsystem must be initialized.
SDLCameras list_cameras(){
    SDLCameras ret;
    int count = 0;
    SDL_CameraID* ids = SDL_GetCameras(&count);
    if (ids == nullptr){
        return ret;
    }
    std::vector<std::string> names;
    for (int c = 0; c < count; c++){
        const char* name = SDL_GetCameraName(ids[c]);
        names.emplace_back(name == nullptr ? "" : name);
    }
    const std::vector<std::string> device_names = make_device_names(names);
    for (int c = 0; c < count; c++){
        ret.ids.emplace_back(ids[c]);
        ret.infos.emplace_back(device_names[c], names[c]);
    }
    SDL_free(ids);
    return ret;
}


//  Only these have a `VideoFormat` to pick them by.
VideoFormat to_VideoFormat(FramePixelFormat pixel_format){
    switch (pixel_format){
    case FramePixelFormat::YUYV:
        return VideoFormat::YUYV;
    case FramePixelFormat::YUV420P:
        return VideoFormat::YUV420P;
    case FramePixelFormat::NV12:
        return VideoFormat::NV12;
    default:
        return VideoFormat::OTHER;
    }
}

FramesPerSecond to_fps(const SDL_CameraSpec& spec){
    return (FramesPerSecond)((double)spec.framerate_numerator / spec.framerate_denominator + 0.5);
}


using ChoiceMap = std::map<
    Resolution,
    std::map<VideoFormat, std::map<size_t, Choice, std::greater<size_t>>>
>;

//  Set "formats" to what the camera offers that we can show, and return the
//  one to open: the desired one, or the nearest the camera has.
std::optional<Choice> choose_spec(
    Logger& logger,
    VideoFormatSet& formats,
    SDL_CameraID camera,
    Resolution desired_resolution,
    VideoFormat desired_format,
    FramesPerSecond desired_fps,
    bool verbose
){
    int count = 0;
    SDL_CameraSpec** specs = SDL_GetCameraSupportedFormats(camera, &count);
    if (specs == nullptr){
        if (verbose){
            logger.log("Unable to read the camera's formats: " + std::string(SDL_GetError()), COLOR_RED);
        }
        return std::nullopt;
    }
    ChoiceMap choices;
    formats.clear();
    for (int c = 0; c < count; c++){
        const SDL_CameraSpec& spec = *specs[c];
        const std::optional<SDLCameraFormat> format = map_SDL_camera_format(spec.format, spec.colorspace);
        if (!format || spec.framerate_denominator <= 0 || !can_convert_YUV_frame(format->pixel_format, spec.width, spec.height)){
            continue;
        }
        const Resolution resolution(spec.width, spec.height);
        const VideoFormat video_format = to_VideoFormat(format->pixel_format);
        const FramesPerSecond fps = to_fps(spec);
        //  Of specs that differ only in color space, keep the first.
        if (choices[resolution][video_format].emplace(fps, Choice{spec, *format}).second){
            formats[resolution][video_format].insert(fps);
        }
    }
    SDL_free(specs);

    if (choices.empty()){
        if (verbose){
            logger.log("No usable resolutions.", COLOR_RED);
        }
        return std::nullopt;
    }

    //  Fall back to the first priority the camera has, or else its largest.
    static constexpr std::array<std::pair<size_t, size_t>, 4> RESOLUTION_PRIORITIES{{
        {3840, 2160}, {1920, 1080}, {2560, 1440}, {1280, 720},
    }};
    auto resolution = choices.find(desired_resolution);
    for (const auto& priority : RESOLUTION_PRIORITIES){
        if (resolution != choices.end()){
            break;
        }
        resolution = choices.find(Resolution(priority.first, priority.second));
    }
    if (resolution == choices.end()){
        resolution = std::prev(choices.end());
    }
    //  The formats go from most to least preferred, and the frame rates from fastest.
    auto format = resolution->second.find(desired_format);
    if (format == resolution->second.end()){
        format = resolution->second.begin();
    }
    auto fps = format->second.find(desired_fps);
    if (fps == format->second.end()){
        fps = format->second.begin();
    }
    return fps->second;
}


//  Return null for a format we don't convert. The surface must have pixels.
std::shared_ptr<const VideoFrame> copy_frame(WallClock timestamp, SDL_Surface& surface, CopiedYUVFramePool& pool){
    const std::optional<SDLCameraFormat> format = map_SDL_camera_format(surface.format, SDL_GetSurfaceColorspace(&surface));
    if (!format){
        return nullptr;
    }
    const YUVFrameView view = make_SDL_camera_view(*format, surface.w, surface.h, surface.pixels, surface.pitch);
    return std::make_shared<CopiedYUVFrame>(timestamp, view, &pool);
}

//  Open the camera at "index" in the mode nearest the desired one, unless another source
//  has it. Return the mode, and the camera in "camera".
std::optional<Choice> open_camera(
    Logger& logger, bool verbose,
    const SDLCameras& cameras, size_t index, VideoFormatSet& formats,
    Resolution resolution, VideoFormat format, FramesPerSecond fps,
    SDL_Camera*& camera
){
    const SDL_CameraID id = cameras.ids[index];
    if (!open_SDL_cameras().insert(id)){
        if (verbose){
            logger.log("The camera is open in another source.", COLOR_RED);
        }
        return std::nullopt;
    }
    const std::optional<Choice> choice = choose_spec(logger, formats, id, resolution, format, fps, verbose);
    if (choice){
        camera = SDL_OpenCamera(id, &choice->spec);
        if (camera != nullptr){
            return choice;
        }
        if (verbose){
            logger.log("Unable to open the camera: " + std::string(SDL_GetError()), COLOR_RED);
        }
    }
    open_SDL_cameras().erase(id);
    return std::nullopt;
}


//  The pump delivers SDL's REMOVED and ADDED events, and only the GUI thread may run it.
//  At most one request is queued.
void request_event_pump(){
    static std::atomic<bool> pending{false};
    if (pending.exchange(true)){
        return;
    }
    queue_on_main_thread([]{
        if (SDL_WasInit(SDL_INIT_CAMERA) != 0){
            SDL_PumpEvents();
            SDL_FlushEvent(SDL_EVENT_CAMERA_DEVICE_REMOVED);
        }
        pending.store(false);
    });
}


//  Give the frame back to SDL, whatever happens.
struct FrameRelease{
    SDL_Camera* camera;
    SDL_Surface* surface;
    ~FrameRelease(){
        SDL_ReleaseCameraFrame(camera, surface);
    }
};


}




CameraBackend::~CameraBackend(){
    if (m_initialized.load(std::memory_order_acquire)){
        SDL_RemoveEventWatch(note_lost_SDL_camera, nullptr);
        SDL_QuitSubSystem(SDL_INIT_CAMERA);
    }
}
bool CameraBackend::initialize(bool verbose) const{
    if (m_initialized.load(std::memory_order_acquire)){
        return true;
    }
    //  SDL asks for this to be on the main thread. The watchdog's reset starts
    //  sources from its own thread.
    run_on_main_thread_and_wait([this, verbose]{
        if (m_initialized.load(std::memory_order_acquire)){
            return;
        }
        //  SDL would otherwise catch SIGINT and SIGTERM and turn them into quit
        //  events that nothing here reads, so the program could not be killed.
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        if (!SDL_InitSubSystem(SDL_INIT_CAMERA)){
            if (verbose){
                global_logger_tagged().log(
                    std::string("SDL camera initialization failed: ") + SDL_GetError(),
                    COLOR_RED
                );
            }
            return;
        }
        //  Nothing reads SDL's event queue. Don't let camera events pile up in it,
        //  except for the loss of a camera, which the watcher takes.
        for (int type = SDL_EVENT_CAMERA_DEVICE_ADDED; type <= SDL_EVENT_CAMERA_DEVICE_DENIED; type++){
            SDL_SetEventEnabled(type, type == SDL_EVENT_CAMERA_DEVICE_REMOVED);
        }
        if (!SDL_AddEventWatch(note_lost_SDL_camera, nullptr)){
            global_logger_tagged().log(
                std::string("SDL can't report lost cameras: ") + SDL_GetError(),
                COLOR_RED
            );
        }
        m_initialized.store(true, std::memory_order_release);
    });
    return m_initialized.load(std::memory_order_acquire);
}
std::vector<CameraInfo> CameraBackend::get_all_cameras() const{
    if (!initialize()){
        return {};
    }
    return list_cameras().infos;
}
std::string CameraBackend::get_camera_name(const CameraInfo& info) const{
    if (initialize()){
        for (const CameraInfo& camera : list_cameras().infos){
            if (camera.device_name() == info.device_name()){
                return camera.description();
            }
        }
    }
    return info.description();
}
std::unique_ptr<VideoSource> CameraBackend::make_video_source(
    Logger& logger,
    const CameraInfo& info,
    Resolution resolution,
    VideoFormat format,
    FramesPerSecond fps
) const{
    //  If initialization failed, still return a source. It finds no camera and
    //  sends no frames, and keeps looking for one.
    initialize();
    return std::make_unique<CameraVideoSource>(*this, logger, info, resolution, format, fps);
}




CameraVideoSource::~CameraVideoSource(){
    m_stopping.store(true, std::memory_order_release);
    if (m_thread){
        m_thread.wait_and_ignore_exceptions();
    }
}
void CameraVideoSource::CameraCloser::operator()(SDL_Camera* camera) const{
    //  Closed first, so no other source tries to open it while it is still open.
    const SDL_CameraID id = SDL_GetCameraID(camera);
    SDL_CloseCamera(camera);
    open_SDL_cameras().erase(id);
    lost_SDL_cameras().erase(id);
}
CameraVideoSource::CameraVideoSource(
    const CameraBackend& backend,
    Logger& logger,
    const CameraInfo& info,
    Resolution desired_resolution,
    VideoFormat desired_format,
    FramesPerSecond desired_fps
)
    //  The source finds a lost camera again itself, so the watchdog has nothing to add:
    //  a reset during the wait would only restart the wait.
    : VideoSource(logger, false)
    , m_logger(logger)
    , m_backend(backend)
    , m_desired_resolution(desired_resolution)
    , m_desired_format(desired_format)
    , m_desired_fps(desired_fps)
    , m_sdl_name(info.description())
    , m_last_frame(logger)
    , m_snapshot_manager(logger, m_last_frame, []() -> bool{
        return GlobalSettings::instance().VIDEO_PIPELINE->FORCE_FULL_COLOR_RANGE;
    })
{
    if (!info){
        return;
    }
    m_logger.log("Starting Camera: Backend = CameraSDL");

    //  If the camera isn't there or won't open, the capture thread waits for it.
    const SDLCameras cameras = list_cameras();
    const std::optional<size_t> index = resolve_camera(m_logger, cameras.infos, info);
    if (index){
        m_sdl_name = cameras.infos[*index].description();
        SDL_Camera* camera = nullptr;
        const std::optional<Choice> choice = open_camera(
            m_logger, true, cameras, *index, m_formats,
            desired_resolution, desired_format, desired_fps, camera
        );
        m_start_open_failed = !choice;
        if (choice){
            m_camera.reset(camera);
            set_mode(Resolution(choice->spec.width, choice->spec.height), to_VideoFormat(choice->format.pixel_format), to_fps(choice->spec));
        }
    }else if (match_camera(cameras.infos, info).type == CameraMatchType::AMBIGUOUS){
        //  The capture thread would open the first camera with the name.
        return;
    }

    //  Last, so nothing that can throw comes after it.
    m_thread = GlobalThreadPools::unlimited_realtime().dispatch_now_blocking([this]{
        capture_loop();
    });
}


void CameraVideoSource::set_mode(Resolution resolution, VideoFormat format, FramesPerSecond fps){
    {
        std::lock_guard<Mutex> lg(m_mode_lock);
        m_resolution = resolution;
        m_format = format;
        m_fps = fps;
    }
    m_mode_known = true;
    m_logger.log(
        "Resolution: " + resolution.to_string() +
        ", Format: " + VideoFormat_database().find(format)->display +
        ", FPS: " + std::to_string(fps)
    );
}
CameraVideoSource::Reopen CameraVideoSource::reconnect(bool verbose){
    //  Not on this thread: the GUI thread may be waiting for it to stop.
    if (!m_backend.m_initialized.load(std::memory_order_acquire)){
        const WallClock now = current_time();
        if (now >= m_next_init){
            m_next_init = now + std::chrono::seconds(5);
            const bool log_init = !m_init_logged;
            m_init_logged = true;
            queue_on_main_thread([backend = &m_backend, log_init]{
                backend->initialize(log_init);
            });
        }
        return Reopen::NOT_THERE;
    }
    request_event_pump();

    const SDLCameras cameras = list_cameras();
    std::vector<std::string> names;
    std::vector<bool> taken;
    for (size_t c = 0; c < cameras.ids.size(); c++){
        names.emplace_back(cameras.infos[c].description());
        taken.emplace_back(open_SDL_cameras().contains(cameras.ids[c]));
    }
    const std::optional<size_t> index = find_camera_to_reopen(names, taken, m_sdl_name);
    if (!index){
        return Reopen::NOT_THERE;
    }

    //  The mode it had, or else the desired one.
    Resolution resolution = m_desired_resolution;
    VideoFormat format = m_desired_format;
    FramesPerSecond fps = m_desired_fps;
    if (m_mode_known){
        resolution = current_resolution();
        format = current_format();
        fps = current_fps();
    }
    VideoFormatSet formats;
    SDL_Camera* camera = nullptr;
    const std::optional<Choice> choice = open_camera(m_logger, verbose, cameras, *index, formats, resolution, format, fps, camera);
    if (!choice){
        return Reopen::FAILED;
    }
    m_camera.reset(camera);

    const Resolution new_resolution(choice->spec.width, choice->spec.height);
    const VideoFormat new_format = to_VideoFormat(choice->format.pixel_format);
    const FramesPerSecond new_fps = to_fps(choice->spec);
    const bool changed = new_resolution != resolution || new_format != format || new_fps != fps;
    if (m_mode_known && changed){
        //  Consumers that cached the start-up resolution are not told.
        m_logger.log("The camera came back in another mode.", COLOR_RED);
    }
    if (!m_mode_known || changed){
        set_mode(new_resolution, new_format, new_fps);
    }
    return Reopen::OPENED;
}


bool CameraVideoSource::wait_for_permission(){
    //  SDL 3.2 returns these as a plain int, SDL 3.4 as SDL_CameraPermissionState.
    enum PermissionState{ DENIED = -1, PENDING = 0, APPROVED = 1 };
    int state = (int)SDL_GetCameraPermissionState(m_camera.get());
    while (state == PENDING && !m_stopping.load(std::memory_order_acquire)){
        SDL_Delay(10);
        state = (int)SDL_GetCameraPermissionState(m_camera.get());
    }
    return state == APPROVED;
}
bool CameraVideoSource::camera_connected() const{
    //  SDL reports an open camera as gone only by REMOVED events, which arrive only on a pump.
    request_event_pump();
    return !lost_SDL_cameras().contains(SDL_GetCameraID(m_camera.get()));
}
//  Runs until the source is destroyed: a lost camera is waited for and opened again.
void CameraVideoSource::capture_loop(){
    try{
        constexpr std::chrono::seconds CONNECTION_CHECK(1);
        constexpr std::chrono::milliseconds RECONNECT_CHECK(500);
        constexpr std::chrono::seconds DENIED_CHECK(5);
        WallClock next_check = current_time() + CONNECTION_CHECK;
        WallClock next_reconnect = current_time();
        bool permitted = false;
        bool told_open_failure = m_start_open_failed;
        bool told_denied = false;
        bool announce_reconnect = false;
        while (!m_stopping.load(std::memory_order_acquire)){
            if (!m_camera){
                const WallClock now = current_time();
                if (now < next_reconnect){
                    //  Short waits, to notice the source being destroyed.
                    SDL_Delay((Uint32)std::min<int64_t>(
                        10, std::chrono::duration_cast<std::chrono::milliseconds>(next_reconnect - now).count() + 1
                    ));
                    continue;
                }
                switch (reconnect(!told_open_failure)){
                case Reopen::NOT_THERE:
                    told_open_failure = false;
                    break;
                case Reopen::FAILED:
                    told_open_failure = true;
                    break;
                case Reopen::OPENED:
                    announce_reconnect = true;
                    told_open_failure = false;
                    permitted = false;
                    next_check = current_time() + CONNECTION_CHECK;
                    break;
                }
                next_reconnect = current_time() + RECONNECT_CHECK;
                continue;
            }
            if (!permitted){
                if (!wait_for_permission()){
                    if (m_stopping.load(std::memory_order_acquire)){
                        break;
                    }
                    if (!told_denied){
                        told_denied = true;
                        m_logger.log("Camera access was denied. Waiting for it to be allowed.", COLOR_RED);
                    }
                    m_camera.reset();
                    next_reconnect = current_time() + DENIED_CHECK;
                    continue;
                }
                told_denied = false;
                permitted = true;
                if (announce_reconnect){
                    announce_reconnect = false;
                    m_logger.log("Camera reconnected.");
                }
            }

            if (current_time() >= next_check){
                next_check = current_time() + CONNECTION_CHECK;
                if (!camera_connected()){
                    m_logger.log("Camera disconnected. Waiting for it to come back.", COLOR_RED);
                    m_camera.reset();
                    next_reconnect = current_time() + RECONNECT_CHECK;
                    continue;
                }
            }

            SDL_Surface* surface = SDL_AcquireCameraFrame(m_camera.get(), nullptr);
            if (surface == nullptr){
                //  SDL3's camera API can only be polled.
                SDL_Delay(1);
                continue;
            }

            //  Same clock as the Qt backends.
            const WallClock timestamp = current_time();
            std::shared_ptr<const VideoFrame> frame;
            {
                //  SDL has few buffers: give this one back before the frame is used.
                FrameRelease release{m_camera.get(), surface};
                if (surface->pixels == nullptr){
                    continue;
                }
                frame = copy_frame(timestamp, *surface, m_frame_pool);
            }
            if (!frame){
                m_logger.log("Camera capture stopped: The frame format can't be converted.", COLOR_RED);
                break;
            }

            m_last_frame.push_frame(frame);
            report_source_frame(std::move(frame));
        }
    }catch (const std::exception& error){
        m_logger.log(std::string("Camera capture stopped: ") + error.what(), COLOR_RED);
    }catch (...){
        m_logger.log("Camera capture stopped: Unknown error.", COLOR_RED);
    }
    //  Capture is over, so let another source have the camera.
    m_camera.reset();
}


QWidget* CameraVideoSource::make_display_QtWidget(QWidget* parent){
    return new VideoSourceRhiDisplay(parent, *this, [this]{
        report_rendered_frame(current_time());
    });
}



}
}
#endif
