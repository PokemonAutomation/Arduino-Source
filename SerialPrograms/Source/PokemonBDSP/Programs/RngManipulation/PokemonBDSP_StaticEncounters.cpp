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
            StaticInteraction::Talk, 45,
            false,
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
            StaticInteraction::Talk, 45,
            false,
            {0.518750, 0.498150, 0.010417, 0.025926},
            {0.508300, 0.474100, 0.031250, 0.074100},
            9, 12, 0.1,
            85,
            0.6, 0.25,
        },
        {
            "mesprit",
            1, 1,
            0.85,
            ScreenFade::Black,
            //  Up into the cave, then left to Mesprit.
            {
                {DPAD_UP, 4300ms, 540ms},
                {DPAD_LEFT, 1000ms, 500ms},
            },
            {0.476563, 0.452924, 0.015625, 0.042616},
            0.7,
            StaticInteraction::Talk, 45,
            true,
            //  The player's eye can't be seen after interacting.
            {0, 0, 0, 0},
            //  All of Mesprit's sway, up and down.
            {0.526042, 0.180556, 0.036458, 0.087963},
            //  Mesprit's own blinks settle the count.
            12, 18, 0.1,
            85,
            1.0, 0.25,
        },
        {
            "dialga",
            1, 1,
            //  The weather outside the Spear Pillar moves over the eye.
            0.75,
            ScreenFade::White,
            //  Up the Spear Pillar, stopping a space short so the encounter can't start early.
            //  Then turn to face the camera.
            {
                {DPAD_UP, 6800ms, 540ms},
                {DPAD_DOWN, 100ms, 500ms},
            },
            {0.4891, 0.4685, 0.0115, 0.0250},
            0.85,
            //  Started early enough for the dialogue box to come up and take its first A press.
            StaticInteraction::StepUp, 8,
            false,
            //  The player's eye is not watched after stepping up, and stepping up adds no rolls.
            {0, 0, 0, 0},
            {0, 0, 0, 0},
            0, 0, 0,
            85,
            0.6, 0.25,
        },
        {
            "palkia",
            1, 1,
            //  The weather outside the Spear Pillar moves over the eye.
            0.75,
            ScreenFade::White,
            //  Up the Spear Pillar, stopping a space short so the encounter can't start early.
            //  Then turn to face the camera.
            {
                {DPAD_UP, 6800ms, 540ms},
                {DPAD_DOWN, 100ms, 500ms},
            },
            {0.4891, 0.4685, 0.0115, 0.0250},
            0.85,
            //  Started early enough for the dialogue box to come up and take its first A press.
            StaticInteraction::StepUp, 8,
            false,
            //  The player's eye is not watched after stepping up, and stepping up adds no rolls.
            {0, 0, 0, 0},
            {0, 0, 0, 0},
            0, 0, 0,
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
