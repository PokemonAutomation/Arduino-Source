/*  Video Source Descriptor
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_VideoSourceDescriptor_H
#define PokemonAutomation_VideoPipeline_VideoSourceDescriptor_H

#include <memory>
#include "Common/Cpp/ImageResolution.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "VideoFormats.h"

namespace PokemonAutomation{

class VideoSource;



enum class VideoSourceType{
    None,
    StillImage,
    VideoPlayback,
    Camera,
};



//    - Describe basic attributes of a video source. The source can be webcam or
//      the capture card that streams a Switch console.
//    - Can load and save the attributes to JSON.
//    - Can call make_VideoSource() to create a VideoSource object that manages
//      the video source and can create UI widget to display it.
//    - After user selects a new video source on the UI, call run_post_select()
//      to do some optional additional stuff after the user's selection, e.g.
//      open a file selection dialog box to continue user interaction.
class VideoSourceDescriptor{
public:
    const VideoSourceType type;

public:
    VideoSourceDescriptor(VideoSourceType p_type)
        : type(p_type)
    {}
    virtual ~VideoSourceDescriptor() = default;

public:
    virtual bool should_reload() const{ return false; }
    virtual bool operator==(const VideoSourceDescriptor& x) const = 0;
    virtual std::string display_name() const = 0;

public:
    //  After user selects a source on the UI, this does any optional additional
    //  interaction (e.g. a file selection dialog) and returns a replacement
    //  descriptor carrying the result. Returns nullptr when no replacement is
    //  needed (the selected descriptor is used as-is). Descriptors are immutable
    //  once published, so this never mutates "this".
    virtual std::shared_ptr<const VideoSourceDescriptor> run_post_select() const { return nullptr; }
    virtual JsonValue to_json() const = 0;

    //  Constructs a fresh, fully-loaded descriptor from a JSON config. This is
    //  the only way descriptors are created from JSON; there is no in-place
    //  load_json(), so a published descriptor is never mutated.
    static std::shared_ptr<const VideoSourceDescriptor> from_json(VideoSourceType type, const JsonValue& json);

public:
    virtual std::unique_ptr<VideoSource> make_VideoSource(
        Logger& logger,
        Resolution resolution,
        VideoFormat format,
        FramesPerSecond fps
    ) const = 0;
};






}
#endif
