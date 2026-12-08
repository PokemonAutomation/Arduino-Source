/*  Camera Info
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_CameraInfo_H
#define PokemonAutomation_VideoPipeline_CameraInfo_H

#include <string>

namespace PokemonAutomation{


class CameraInfo{
public:
    CameraInfo() = default;
    explicit CameraInfo(std::string device_name)
        : m_device_name(std::move(device_name))
    {}
    //  The description is the device's human-readable name. Unlike the device name
    //  (which is a positional index on some Qt backends), it survives replugging.
    CameraInfo(std::string device_name, std::string description)
        : m_device_name(std::move(device_name))
        , m_description(std::move(description))
    {}

    void clear(){
        m_device_name.clear();
        m_description.clear();
    }

    explicit operator bool() const{ return !m_device_name.empty(); }
    const std::string& device_name() const{ return m_device_name; }
    const std::string& description() const{ return m_description; }

    std::string display_name() const;

    //  An entry with no description equals any entry with the same ID.
    bool operator==(const CameraInfo& info) const{
        if (m_device_name != info.m_device_name){
            return false;
        }
        return m_description.empty() || info.m_description.empty() || m_description == info.m_description;
    }

private:
    std::string m_device_name;
    std::string m_description;
};



}
#endif
