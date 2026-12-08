/*  Camera Matching
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "CameraMatching.h"

namespace PokemonAutomation{


CameraMatch match_camera(const std::vector<CameraInfo>& devices, const CameraInfo& saved){
    if (!saved){
        return CameraMatch();
    }

    //  Devices with the saved description.
    std::vector<size_t> named;
    if (!saved.description().empty()){
        for (size_t c = 0; c < devices.size(); c++){
            if (devices[c].description() == saved.description()){
                named.push_back(c);
            }
        }
    }

    if (named.size() == 1){
        size_t index = named[0];
        bool is_same_id = devices[index].device_name() == saved.device_name();
        return CameraMatch{is_same_id ? CameraMatchType::ID : CameraMatchType::DESCRIPTION, index};
    }

    if (named.size() > 1){
        for (size_t index : named){
            if (devices[index].device_name() == saved.device_name()){
                return CameraMatch{CameraMatchType::ID, index};
            }
        }
        return CameraMatch{CameraMatchType::AMBIGUOUS, 0};
    }

    //  No device has the saved description, if any. Only the ID is left to go by.
    for (size_t c = 0; c < devices.size(); c++){
        if (devices[c].device_name() == saved.device_name()){
            return CameraMatch{CameraMatchType::ID, c};
        }
    }
    return CameraMatch();
}


std::optional<size_t> resolve_camera(
    Logger& logger,
    const std::vector<CameraInfo>& devices,
    const CameraInfo& saved
){
    CameraMatch match = match_camera(devices, saved);
    switch (match.type){
    case CameraMatchType::ID:
        if (!saved.description().empty() && devices[match.index].description() != saved.description()){
            logger.log("No camera named " + saved.description() + "; using camera ID " + saved.device_name() + ".");
        }
        return match.index;
    case CameraMatchType::DESCRIPTION:
        logger.log(
            "Saved camera ID " + saved.device_name() + " is now a different device or missing; using camera named " +
            saved.description() + " (ID " + devices[match.index].device_name() + ")."
        );
        return match.index;
    case CameraMatchType::AMBIGUOUS:
        logger.log("Several cameras are named " + saved.description() + ". Select the camera again.", COLOR_RED);
        break;
    case CameraMatchType::NOT_FOUND:
        logger.log("Camera not found: " + saved.device_name(), COLOR_RED);
        break;
    }
    return std::nullopt;
}



}
