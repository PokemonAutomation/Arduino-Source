/*  Audio Source Descriptor
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "AudioSourceDescriptor.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Sources/AudioSource_Null.h"
#include "Sources/AudioSource_File.h"
#include "Sources/AudioSource_Device.h"

namespace PokemonAutomation{


std::shared_ptr<const AudioSourceDescriptor> AudioSourceDescriptor::from_json(AudioSourceType type, const JsonValue& json){
    switch (type){
    case AudioSourceType::File:
        return AudioSourceDescriptor_File::from_json(json);
    case AudioSourceType::Device:
        return AudioSourceDescriptor_Device::from_json(json);
    default:
        return std::make_shared<const AudioSourceDescriptor_Null>();
    }
}


}
