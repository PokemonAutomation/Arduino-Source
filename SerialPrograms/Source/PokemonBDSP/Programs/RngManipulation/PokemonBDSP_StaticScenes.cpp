/*  BDSP Static Scenes
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "PokemonBDSP_StaticScenes.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


namespace{

const std::vector<StaticScene>& static_scenes(){
    static const std::vector<StaticScene> scenes{
        {
            "azelf",
            1, 1,
            //  Up to Azelf, then a step right to face it.
            //  The step is held longer than needed, which only walks into Azelf.
            {
                {DPAD_UP, 4000ms, 540ms},
                {DPAD_RIGHT, 940ms, 500ms},
            },
            {0.507812, 0.452924, 0.015625, 0.042616},
            {0.518750, 0.498150, 0.010417, 0.025926},
            {0.508300, 0.474100, 0.031250, 0.074100},
            //  Azelf's tail passes near the player's eye.
            0.7,
            9, 12, 0.1,
            85,
            0.6, 0.25,
        },
        {
            "uxie",
            1, 1,
            //  Straight up runs into Uxie, where the player's eye can't be seen.
            //  A step left and a step up puts the player beside it, and a step right faces it.
            //  The last step is held longer than needed, which only walks into Uxie.
            {
                {DPAD_UP, 5510ms, 540ms},
                {DPAD_LEFT, 240ms, 500ms},
                {DPAD_UP, 240ms, 500ms},
                {DPAD_RIGHT, 940ms, 500ms},
            },
            //  The player stands where it does beside Azelf, so the eye boxes are the same.
            {0.507812, 0.452924, 0.015625, 0.042616},
            {0.518750, 0.498150, 0.010417, 0.025926},
            {0.508300, 0.474100, 0.031250, 0.074100},
            0.7,
            9, 12, 0.1,
            85,
            0.6, 0.25,
        },
    };
    return scenes;
}

}


const StaticScene* static_scene(const std::string& target_slug){
    for (const StaticScene& scene : static_scenes()){
        if (target_slug == scene.target_slug){
            return &scene;
        }
    }
    return nullptr;
}


}
}
}
