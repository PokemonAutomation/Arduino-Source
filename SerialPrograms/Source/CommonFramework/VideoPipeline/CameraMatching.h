/*  Camera Matching
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_VideoPipeline_CameraMatching_H
#define PokemonAutomation_VideoPipeline_CameraMatching_H

#include <stddef.h>
#include <optional>
#include <vector>
#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CameraInfo.h"

namespace PokemonAutomation{


enum class CameraMatchType{
    NOT_FOUND,
    ID,             //  The matched device has the saved ID.
    DESCRIPTION,    //  The matched device has the saved description, but another ID.
    AMBIGUOUS,      //  Several devices have the saved description and none has the ID.
};

struct CameraMatch{
    CameraMatchType type = CameraMatchType::NOT_FOUND;
    size_t index = 0;   //  Only valid for ID and DESCRIPTION.
};


//  Find the saved camera among the available ones. The description wins over the ID,
//  since IDs can be positional. Identical devices are told apart by ID, never guessed.
CameraMatch match_camera(const std::vector<CameraInfo>& devices, const CameraInfo& saved);

//  Index of the device to start for the saved camera, or nothing if there is none or
//  it is ambiguous. Logs when the device is not simply the one with the saved ID.
std::optional<size_t> resolve_camera(
    Logger& logger,
    const std::vector<CameraInfo>& devices,
    const CameraInfo& saved
);



}
#endif
