/*  Video Source (Camera)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CommonFramework/VideoPipeline/Backends/CameraImplementations.h"
#include "CommonFramework/VideoPipeline/VideoSource.h"
#include "VideoSource_Camera.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{



bool VideoSourceDescriptor_Camera::operator==(const VideoSourceDescriptor& x) const{
    if (typeid(*this) != typeid(x)){
        return false;
    }
    return m_info == static_cast<const VideoSourceDescriptor_Camera&>(x).m_info;
}
std::string VideoSourceDescriptor_Camera::display_name() const{
    return m_info.display_name();
}

JsonValue VideoSourceDescriptor_Camera::to_json() const{
    return m_info.device_name();
}
std::shared_ptr<const VideoSourceDescriptor_Camera> VideoSourceDescriptor_Camera::from_json(const JsonValue& json){
    const std::string* name = json.to_string();
    if (name != nullptr){
        return std::make_shared<const VideoSourceDescriptor_Camera>(CameraInfo(*name));
    }
    return std::make_shared<const VideoSourceDescriptor_Camera>();
}

std::unique_ptr<VideoSource> VideoSourceDescriptor_Camera::make_VideoSource(
    Logger& logger,
    Resolution resolution,
    VideoFormat format,
    FramesPerSecond fps
) const{
//    cout << "format = " << (int)format << endl;
    return get_camera_backend().make_video_source(
        logger,
        m_info,
        resolution,
        format,
        fps
    );
}




}


