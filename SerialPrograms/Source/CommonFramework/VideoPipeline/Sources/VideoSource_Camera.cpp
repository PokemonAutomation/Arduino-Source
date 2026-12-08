/*  Video Source (Camera)
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Json/JsonObject.h"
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

//  Old saves are just the device ID as a string. New ones add the description.
JsonValue VideoSourceDescriptor_Camera::to_json() const{
    if (m_info.description().empty()){
        return m_info.device_name();
    }
    JsonObject obj;
    obj["ID"] = m_info.device_name();
    obj["Name"] = m_info.description();
    return obj;
}
std::shared_ptr<const VideoSourceDescriptor_Camera> VideoSourceDescriptor_Camera::from_json(const JsonValue& json){
    const std::string* name = json.to_string();
    if (name != nullptr){
        return std::make_shared<const VideoSourceDescriptor_Camera>(CameraInfo(*name));
    }
    const JsonObject* obj = json.to_object();
    if (obj == nullptr){
        return std::make_shared<const VideoSourceDescriptor_Camera>();
    }
    name = obj->get_string("ID");
    if (name == nullptr){
        return std::make_shared<const VideoSourceDescriptor_Camera>();
    }
    const std::string* description = obj->get_string("Name");
    return std::make_shared<const VideoSourceDescriptor_Camera>(
        CameraInfo(*name, description != nullptr ? *description : std::string())
    );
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


