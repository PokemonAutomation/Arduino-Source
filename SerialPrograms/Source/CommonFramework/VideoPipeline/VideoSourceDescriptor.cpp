/*  Video Source Descriptor
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "VideoSourceDescriptor.h"
#include "Sources/VideoSource_StillImage.h"
#include "Sources/VideoSource_Camera.h"
#include "Sources/VideoSource_Null.h"

namespace PokemonAutomation{



std::shared_ptr<const VideoSourceDescriptor> VideoSourceDescriptor::from_json(VideoSourceType type, const JsonValue& json){
    switch (type){
    case VideoSourceType::StillImage:
        return VideoSourceDescriptor_StillImage::from_json(json);
    case VideoSourceType::Camera:
        return VideoSourceDescriptor_Camera::from_json(json);
    default:
        return std::make_shared<const VideoSourceDescriptor_Null>();
    }
}



}
