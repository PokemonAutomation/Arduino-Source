/*  SDL Camera Registry
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef PA_SDL

#include "SDLCameraRegistry.h"

namespace PokemonAutomation{


SDLCameraIDs& open_SDL_cameras(){
    static SDLCameraIDs ids;
    return ids;
}
SDLCameraIDs& lost_SDL_cameras(){
    static SDLCameraIDs ids;
    return ids;
}
bool SDLCALL note_lost_SDL_camera(void*, SDL_Event* event){
    if (event->type == SDL_EVENT_CAMERA_DEVICE_REMOVED){
        lost_SDL_cameras().insert(event->cdevice.which);
    }
    return true;
}



}
#endif
