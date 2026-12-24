/*  Console System Option
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  This class represents the serializable state of a console.
 *  This class maintains no runtime state or UI and is not thread-safe.
 *
 */

#ifndef PokemonAutomation_GameConsole_ConsoleSystemOption_H
#define PokemonAutomation_GameConsole_ConsoleSystemOption_H

#include "Common/Cpp/Containers/FixedLimitVector.h"
#include "Common/Cpp/Options/ConfigOption.h"
#include "CommonFramework/AudioPipeline/AudioOption.h"
#include "CommonFramework/VideoPipeline/VideoSourceOption.h"
#include "CommonFramework/VideoPipeline/VideoOverlayOption.h"
#include "CommonFramework/Panels/ProgramDescriptor.h"
#include "Controllers/ControllerOption.h"

namespace PokemonAutomation{
namespace GameConsole{


class ConsoleSystemOption final{
    static const std::string JSON_CAMERA;
    static const std::string JSON_VIDEO;
    static const std::string JSON_AUDIO;
    static const std::string JSON_OVERLAY;
    static const std::string JSON_CONTROLLER;
    static const std::string JSON_CONTROLLERS;

public:
    //  JSON key for the extra (polymorphic) option. Public so ConsoleSystemSession
    //  can splice its own extra option into the serialized config.
    static const std::string JSON_OPTIONS;

    ConsoleSystemOption(
        size_t num_controllers,
        std::unique_ptr<ConfigOption> extra_option = nullptr
    );

    JsonValue to_json() const;
    void load_json(const JsonValue& json);


public:
    VideoSourceOption m_video;
    AudioOption m_audio;
    VideoOverlayOption m_overlay;
    FixedLimitVector<ControllerOption> m_controllers;
    std::unique_ptr<ConfigOption> m_extra_option;
};




}
}
#endif
