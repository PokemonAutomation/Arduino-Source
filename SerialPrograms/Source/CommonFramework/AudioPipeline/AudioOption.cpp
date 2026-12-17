/*  Audio Selector
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/EnumStringMap.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Json/JsonObject.h"
#include "Sources/AudioSource_Null.h"
#include "Sources/AudioSource_File.h"
#include "Sources/AudioSource_Device.h"
#include "AudioOption.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{


const std::string AudioOption::JSON_INPUT_FORMAT = "InputFormat";
const std::string AudioOption::JSON_OUTPUT_DEVICE = "OutputDevice";
const std::string AudioOption::JSON_AUDIO_VIS = "AudioVisualization";
const std::string AudioOption::JSON_AUDIO_VOLUME = "Volume";


const EnumStringMap<AudioSourceType> AUDIO_TYPE_STRINGS{
    {AudioSourceType::None,     "InputSource_None"},
    {AudioSourceType::File,     "InputSource_File"},
    {AudioSourceType::Device,   "InputSource_Device"},
};


AudioOption::AudioDisplayType AudioOption::stringToAudioDisplayType(const std::string& value){
    if (value == "FREQ_BARS"){
        return AudioDisplayType::FREQ_BARS;
    }else if (value == "SPECTROGRAM"){
        return AudioDisplayType::SPECTROGRAM;
    }
    return AudioDisplayType::NO_DISPLAY;
}

std::string AudioOption::audioDisplayTypeToString(AudioOption::AudioDisplayType type){
    switch(type){
    case AudioDisplayType::FREQ_BARS:
        return "FREQ_BARS";
    case AudioDisplayType::SPECTROGRAM:
        return "SPECTROGRAM";
    case AudioDisplayType::NO_DISPLAY:
    default:
        return "NO_DISPLAY";
    }
}

AudioOption::AudioOption()
    : m_input_source(new AudioSourceDescriptor_Null())
{}

AudioOption::AudioOption(const AudioOption& x)
    : m_input_source(new AudioSourceDescriptor_Null())
{
    WriteSpinLock lg(m_lock);
    ReadSpinLock lg2(x.m_lock);
    //  Same semantics as the implicit copy: the descriptors are shared.
    m_input_source = x.m_input_source;
    m_input_cache = x.m_input_cache;
    m_input_choice = x.m_input_choice;
    m_output_device = x.m_output_device;
    m_display_type = x.m_display_type;
    m_volume = x.m_volume;
}

AudioOption& AudioOption::operator=(const AudioOption& x){
    if (this == &x){
        return *this;
    }
    //  Lock the destination for writing and the source for reading. This assumes
    //  that two AudioOptions are never assigned to each other concurrently from
    //  two threads in opposite directions, which is true today: assignments only
    //  happen through AudioSession::save()/load(), under that session's lock.
    WriteSpinLock lg(m_lock);
    ReadSpinLock lg2(x.m_lock);
    m_input_source = x.m_input_source;
    m_input_cache = x.m_input_cache;
    m_input_choice = x.m_input_choice;
    m_output_device = x.m_output_device;
    m_display_type = x.m_display_type;
    m_volume = x.m_volume;
    return *this;
}

std::shared_ptr<AudioSourceDescriptor> AudioOption::input_source() const{
    ReadSpinLock lg(m_lock);
    return m_input_source;
}

AudioInputChoice AudioOption::input_choice() const{
    ReadSpinLock lg(m_lock);
    return m_input_choice;
}

void AudioOption::set_input(std::shared_ptr<AudioSourceDescriptor> descriptor){
    WriteSpinLock lg(m_lock);
    m_input_cache[descriptor->type] = descriptor;
    m_input_source = std::move(descriptor);
}

std::shared_ptr<AudioSourceDescriptor> AudioOption::get_input_from_cache(AudioSourceType type){
    {
        ReadSpinLock lg(m_lock);
        auto iter = m_input_cache.find(type);
        if (iter != m_input_cache.end()){
            return iter->second;
        }
    }
//    cout << "Cache Miss: " << (int)type << endl;
    //  Build the descriptor outside of the lock, then insert under it.
    std::shared_ptr<AudioSourceDescriptor> descriptor;
    switch (type){
    case AudioSourceType::None:
        descriptor.reset(new AudioSourceDescriptor_Null());
        break;
    case AudioSourceType::File:
        descriptor.reset(new AudioSourceDescriptor_File());
        break;
    case AudioSourceType::Device:
        descriptor.reset(new AudioSourceDescriptor_Device());
        break;
    default:;
        descriptor.reset(new AudioSourceDescriptor_Null());
    }
    WriteSpinLock lg(m_lock);
    //  Another thread may have inserted one while we were building.
    auto iter = m_input_cache.find(type);
    if (iter != m_input_cache.end()){
        return iter->second;
    }
    m_input_cache[descriptor->type] = descriptor;
    return descriptor;
}

AudioDeviceInfo AudioOption::output_device() const{
    ReadSpinLock lg(m_lock);
    return m_output_device;
}

AudioOption::AudioDisplayType AudioOption::display_type() const{
    ReadSpinLock lg(m_lock);
    return m_display_type;
}

double AudioOption::volume() const{
    ReadSpinLock lg(m_lock);
    return m_volume;
}

void AudioOption::set_output_device(AudioDeviceInfo info){
    WriteSpinLock lg(m_lock);
    m_output_device = std::move(info);
}

void AudioOption::set_display_type(AudioDisplayType type){
    WriteSpinLock lg(m_lock);
    m_display_type = type;
}

void AudioOption::set_volume(double volume){
    WriteSpinLock lg(m_lock);
    m_volume = volume;
}

void AudioOption::set_input_choice(const AudioInputChoice& choice){
    WriteSpinLock lg(m_lock);
    m_input_choice = choice;
}

void AudioOption::load_json(const JsonValue& json){
    const JsonObject* obj = json.to_object();
    if (obj == nullptr){
        return;
    }

//    std::unique_ptr<AudioSourceDescriptor> input_source;

    const std::string* str;

    for (const auto& item : AUDIO_TYPE_STRINGS){
        const JsonValue* params = obj->get_value(AUDIO_TYPE_STRINGS.get_string(item.first));
        if (params == nullptr){
            continue;
        }
        std::shared_ptr<AudioSourceDescriptor> descriptor = get_input_from_cache(item.first);
        descriptor->load_json(*params);
        WriteSpinLock lg(m_lock);
        m_input_cache[descriptor->type] = std::move(descriptor);
    }

    AudioSourceType current_type;
    {
        ReadSpinLock lg(m_lock);
        current_type = m_input_source->type;
    }
    str = obj->get_string("InputSourceType");
    std::shared_ptr<AudioSourceDescriptor> input_source = get_input_from_cache(
        str != nullptr
            ? AUDIO_TYPE_STRINGS.get_enum(*str, current_type)
            : current_type
    );
    {
        WriteSpinLock lg(m_lock);
        m_input_source = input_source;
    }


    str = obj->get_string(JSON_INPUT_FORMAT);
    if (str != nullptr && !str->empty()){
        for (const AudioInputChoice& choice : input_source->supported_formats()){
            if (choice.display_name() == *str){
                set_input_choice(choice);
                break;
            }
        }
    }

    str = obj->get_string(JSON_OUTPUT_DEVICE);
    if (str != nullptr){
        set_output_device(AudioDeviceInfo(*str));
    }
    str = obj->get_string(JSON_AUDIO_VIS);
    if (str != nullptr){
        set_display_type(stringToAudioDisplayType(*str));
    }
    double volume;
    if (obj->read_float(volume, JSON_AUDIO_VOLUME)){
        volume = std::max(volume, 0.0);
        volume = std::min(volume, 1.0);
        set_volume(volume);
    }
}

JsonValue AudioOption::to_json() const{
    //  Snapshot under the lock, then serialize outside of it. The descriptors
    //  are shared, but their to_json() only touches their own state.
    std::shared_ptr<AudioSourceDescriptor> input_source;
    std::map<AudioSourceType, std::shared_ptr<AudioSourceDescriptor>> cache;
    AudioInputChoice input_choice;
    AudioDeviceInfo output_device;
    AudioDisplayType display_type;
    double volume;
    {
        ReadSpinLock lg(m_lock);
        input_source = m_input_source;
        cache = m_input_cache;
        input_choice = m_input_choice;
        output_device = m_output_device;
        display_type = m_display_type;
        volume = m_volume;
    }

    JsonObject root;

    root["InputSourceType"] = AUDIO_TYPE_STRINGS.get_string(input_source->type);

    for (const auto& item : cache){
        root[AUDIO_TYPE_STRINGS.get_string(item.first)] = item.second->to_json();
    }

    root[JSON_INPUT_FORMAT] = input_choice.display_name();
    root[JSON_OUTPUT_DEVICE] = output_device.device_name();
    root[JSON_AUDIO_VIS] = audioDisplayTypeToString(display_type);
    root[JSON_AUDIO_VOLUME] = volume;
    return root;
}





}
