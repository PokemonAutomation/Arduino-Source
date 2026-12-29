/*  SDL Camera Registry
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The SDL cameras that sources hold open, and the ones SDL reported as lost.
 *
 */

#ifndef PokemonAutomation_VideoPipeline_SDLCameraRegistry_H
#define PokemonAutomation_VideoPipeline_SDLCameraRegistry_H

#ifdef PA_SDL

#include <mutex>
#include <set>
#include <SDL3/SDL_camera.h>
#include <SDL3/SDL_events.h>
#include "Common/Cpp/Concurrency/Mutex.h"

namespace PokemonAutomation{


//  A thread-safe set of camera IDs.
class SDLCameraIDs{
public:
    //  Return false if it was already there.
    bool insert(SDL_CameraID id){
        std::lock_guard<Mutex> lg(m_lock);
        return m_ids.insert(id).second;
    }
    void erase(SDL_CameraID id){
        std::lock_guard<Mutex> lg(m_lock);
        m_ids.erase(id);
    }
    bool contains(SDL_CameraID id) const{
        std::lock_guard<Mutex> lg(m_lock);
        return m_ids.find(id) != m_ids.end();
    }

private:
    mutable Mutex m_lock;
    std::set<SDL_CameraID> m_ids;
};

//  Cameras that a source has open, so that two sources never take the same one.
SDLCameraIDs& open_SDL_cameras();

//  Cameras SDL reported as removed. SDL lists an open camera as present and sends black
//  frames from it, and tells of the loss only by REMOVED events, which arrive only on a pump.
SDLCameraIDs& lost_SDL_cameras();

//  An event watcher that notes the REMOVED events in `lost_SDL_cameras()`.
bool SDLCALL note_lost_SDL_camera(void* userdata, SDL_Event* event);



}
#endif
#endif
