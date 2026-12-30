/*  Audio Pipeline Options
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_AudioPipeline_AudioPipelineOptions_H
#define PokemonAutomation_AudioPipeline_AudioPipelineOptions_H

#include "Common/Cpp/Options/GroupOption.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "Common/Cpp/Options/FloatingPointOption.h"
#include "CommonFramework/StaticGlobals.h"

namespace PokemonAutomation{


class AudioPipelineOptions : public GroupOption{
public:
    AudioPipelineOptions()
        : GroupOption(
            "Audio Pipeline",
            LockMode::LOCK_WHILE_RUNNING,
            GroupOption::EnableMode::ALWAYS_ENABLED,
            true,
            false
        )
        , FILE_VOLUME_SCALE(
            "<b>Audio File Input Volume Scale:</b><br>"
            "Multiply audio file playback by this factor. (This is linear scale. So each factor of 10 is 20dB.)",
            LockMode::UNLOCK_WHILE_RUNNING,
            0.31622776601683793320, //  -10dB
            -10000, 10000
        )
        , DEVICE_VOLUME_SCALE(
            "<b>Audio Device Input Volume Scale:</b><br>"
            "Multiply audio device input by this factor. (This is linear scale. So each factor of 10 is 20dB.)",
            LockMode::UNLOCK_WHILE_RUNNING,
            1.0, -10000, 10000
        )
        , USE_KAISER_WINDOW(
            "<b>Use Kaiser Window:</b><br>"
            "Use Kaiser Window for FFTs.",
            LockMode::UNLOCK_WHILE_RUNNING,
            true
        )
        , SHOW_RECORD_FREQUENCIES(
            "<b>Show Record Frequencies:</b><br>"
            "Show option to record audio frequencies.",
            LockMode::UNLOCK_WHILE_RUNNING,
            false
        )
        , AUTO_RESET_SECONDS(
            "<b>Audio Auto-Reset:</b><br>"
            "Attempt to reset the audio if this many seconds has elapsed since the last audio frame (in order to fix issues with RDP disconnection, etc).",
            LockMode::UNLOCK_WHILE_RUNNING,
            5
        )
        , VISUALIZATION_FPS(
            "<b>Visualization FPS Limit:</b><br>"
            "Limit the frame rate of the audio visualization to reduce GUI thread contention.",
            LockMode::UNLOCK_WHILE_RUNNING,
            60,
            1, 240
        )
    {
        PA_ADD_OPTION(FILE_VOLUME_SCALE);
        PA_ADD_OPTION(DEVICE_VOLUME_SCALE);
        PA_ADD_OPTION(USE_KAISER_WINDOW);
        if (STATIC_GLOBALS.DEVELOPER_MODE){
            PA_ADD_OPTION(SHOW_RECORD_FREQUENCIES);
        }
        PA_ADD_OPTION(AUTO_RESET_SECONDS);
        PA_ADD_OPTION(VISUALIZATION_FPS);
    }

public:
    FloatingPointOption FILE_VOLUME_SCALE;
    FloatingPointOption DEVICE_VOLUME_SCALE;
    BooleanCheckBoxOption USE_KAISER_WINDOW;
    BooleanCheckBoxOption SHOW_RECORD_FREQUENCIES;
    SimpleIntegerOption<uint8_t> AUTO_RESET_SECONDS;
    SimpleIntegerOption<uint8_t> VISUALIZATION_FPS;
};



}
#endif
