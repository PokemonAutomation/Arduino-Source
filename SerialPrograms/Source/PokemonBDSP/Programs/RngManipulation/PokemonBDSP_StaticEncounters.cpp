/*  BDSP Static Encounters
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "PokemonBDSP_StaticEncounters.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace std::chrono_literals;


namespace{

const std::vector<StaticEncounter>& static_encounters(){
    static const std::vector<StaticEncounter> encounters{
        {
            "azelf",
            1, 1,
            0.85,
            ScreenFade::Black,
            //  Up to Azelf, then a step right to face it.
            //  The step is held longer than needed, which only walks into Azelf.
            {
                {DPAD_UP, 4000ms, 540ms},
                {DPAD_RIGHT, 1000ms, 500ms},
            },
            {0.507812, 0.452924, 0.015625, 0.042616},
            //  Azelf's tail passes near the player's eye.
            0.7,
            45,
            {0.518750, 0.498150, 0.010417, 0.025926},
            {0.508300, 0.474100, 0.031250, 0.074100},
            9, 12, 0.1,
            85,
            0.6, 0.25,
        },
        {
            "uxie",
            1, 1,
            0.85,
            ScreenFade::Black,
            //  Straight up runs into Uxie, where the player's eye can't be seen.
            //  A step left and a step up puts the player beside it, and a step right faces it.
            //  The last step is held longer than needed, which only walks into Uxie.
            {
                {DPAD_UP, 5500ms, 540ms},
                {DPAD_LEFT, 240ms, 500ms},
                {DPAD_UP, 240ms, 500ms},
                {DPAD_RIGHT, 940ms, 500ms},
            },
            //  The player stands where it does beside Azelf, so the eye boxes are the same.
            {0.507812, 0.452924, 0.015625, 0.042616},
            0.7,
            45,
            {0.518750, 0.498150, 0.010417, 0.025926},
            {0.508300, 0.474100, 0.031250, 0.074100},
            9, 12, 0.1,
            85,
            0.6, 0.25,
        },
    };
    return encounters;
}

}


const StaticEncounter* static_encounter(const std::string& target_slug){
    for (const StaticEncounter& encounter : static_encounters()){
        if (target_slug == encounter.target_slug){
            return &encounter;
        }
    }
    return nullptr;
}


}
}
}
