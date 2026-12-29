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
            .target_slug = "azelf",
            .humanoids = 1,
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::Outside,
            .outside_eye_steadiness = 0.85,
            .entrance_fade = ScreenFade::Black,
            //  Up to Azelf, then a step right to face it.
            //  The step is held longer than needed, which only walks into Azelf.
            .walk_to_pokemon = {
                {DPAD_UP, 4000ms, 540ms},
                {DPAD_RIGHT, 1000ms, 500ms},
            },
            .beside_eye_box = {0.507812, 0.452924, 0.015625, 0.042616},
            //  Azelf's tail passes near the player's eye.
            .eye_steadiness = 0.7,
            .interaction = StaticInteraction::Talk,
            .interact_ahead_seconds = 45,
            .interacting_eye_box = {0.518750, 0.498150, 0.010417, 0.025926},
            .interacting_search_box = {0.508300, 0.474100, 0.031250, 0.074100},
            .interact_least_rolls = 9,
            .interact_most_rolls = 12,
            .interact_none_chance = 0.1,
            .start_advances = 85,
            .battle_gap_seconds = 0.6,
            .battle_gap_spread_seconds = 0.25,
        },
        {
            .target_slug = "uxie",
            .humanoids = 1,
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::Outside,
            .outside_eye_steadiness = 0.85,
            .entrance_fade = ScreenFade::Black,
            //  Straight up runs into Uxie, where the player's eye can't be seen.
            //  A step left and a step up puts the player beside it, and a step right faces it.
            //  The last step is held longer than needed, which only walks into Uxie.
            .walk_to_pokemon = {
                {DPAD_UP, 5500ms, 540ms},
                {DPAD_LEFT, 240ms, 500ms},
                {DPAD_UP, 240ms, 500ms},
                {DPAD_RIGHT, 940ms, 500ms},
            },
            //  The player stands where it does beside Azelf, so the eye boxes are the same.
            .beside_eye_box = {0.507812, 0.452924, 0.015625, 0.042616},
            .eye_steadiness = 0.7,
            .interaction = StaticInteraction::Talk,
            .interact_ahead_seconds = 45,
            .interacting_eye_box = {0.518750, 0.498150, 0.010417, 0.025926},
            .interacting_search_box = {0.508300, 0.474100, 0.031250, 0.074100},
            .interact_least_rolls = 9,
            .interact_most_rolls = 12,
            .interact_none_chance = 0.1,
            .start_advances = 85,
            .battle_gap_seconds = 0.6,
            .battle_gap_spread_seconds = 0.25,
        },
        {
            .target_slug = "mesprit",
            .humanoids = 1,
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::Outside,
            .outside_eye_steadiness = 0.85,
            .entrance_fade = ScreenFade::Black,
            //  Up into the cave, then left to Mesprit.
            .walk_to_pokemon = {
                {DPAD_UP, 4300ms, 540ms},
                {DPAD_LEFT, 1000ms, 500ms},
            },
            .beside_eye_box = {0.476563, 0.452924, 0.015625, 0.042616},
            .eye_steadiness = 0.7,
            .interaction = StaticInteraction::Talk,
            .interact_ahead_seconds = 45,
            .watch_pokemon_eye = true,
            //  All of Mesprit's sway, up and down.
            .interacting_search_box = {0.526042, 0.180556, 0.036458, 0.087963},
            .interact_least_rolls = 12,
            .interact_most_rolls = 18,
            .interact_none_chance = 0.1,
            .start_advances = 85,
            .battle_gap_seconds = 1.0,
            .battle_gap_spread_seconds = 0.25,
        },
        {
            .target_slug = "cresselia",
            .humanoids = 1,
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::SecretBase,
            .entrance_fade = ScreenFade::Black,
            //  Straight up runs into Cresselia.
            //  Up is held longer than needed, which only walks into Cresselia.
            //  Then turn to face the camera, away from Cresselia's glowing ring.
            .walk_to_pokemon = {
                {DPAD_UP, 3000ms, 540ms},
                {DPAD_DOWN, 100ms, 500ms},
            },
            .beside_eye_box = {0.4844, 0.4694, 0.0115, 0.0250},
            .eye_steadiness = 0.85,
            .interaction = StaticInteraction::TimedTalk,
            .interact_ahead_seconds = 4,
            .interact_least_rolls = 15,
            .interact_most_rolls = 15,
            .start_advances = 85,
            //  About when Cresselia teleports away.
            .battle_gap_seconds = 4.15,
            .battle_gap_spread_seconds = 0.25,
        },
        {
            .target_slug = "dialga",
            .humanoids = 1,
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::Outside,
            //  The weather outside the Spear Pillar moves over the eye.
            .outside_eye_steadiness = 0.75,
            .entrance_fade = ScreenFade::White,
            //  Up the Spear Pillar, stopping a space short so the encounter can't start early.
            //  Then turn to face the camera.
            .walk_to_pokemon = {
                {DPAD_UP, 6800ms, 540ms},
                {DPAD_DOWN, 100ms, 500ms},
            },
            .beside_eye_box = {0.4891, 0.4685, 0.0115, 0.0250},
            .eye_steadiness = 0.85,
            //  Started early enough for the dialogue box to come up and take its first A press.
            .interaction = StaticInteraction::StepUp,
            .interact_ahead_seconds = 8,
            .start_advances = 85,
            .battle_gap_seconds = 0.6,
            .battle_gap_spread_seconds = 0.25,
        },
        {
            .target_slug = "palkia",
            .humanoids = 1,
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::Outside,
            //  The weather outside the Spear Pillar moves over the eye.
            .outside_eye_steadiness = 0.75,
            .entrance_fade = ScreenFade::White,
            //  Up the Spear Pillar, stopping a space short so the encounter can't start early.
            //  Then turn to face the camera.
            .walk_to_pokemon = {
                {DPAD_UP, 6800ms, 540ms},
                {DPAD_DOWN, 100ms, 500ms},
            },
            .beside_eye_box = {0.4891, 0.4685, 0.0115, 0.0250},
            .eye_steadiness = 0.85,
            //  Started early enough for the dialogue box to come up and take its first A press.
            .interaction = StaticInteraction::StepUp,
            .interact_ahead_seconds = 8,
            .start_advances = 85,
            .battle_gap_seconds = 0.6,
            .battle_gap_spread_seconds = 0.25,
        },
        {
            .target_slug = "arceus",
            .humanoids = 1,
            //  Arceus already blinks while the player is at the bottom of the stairs.
            .pokemon = 1,
            .recovery_place = StaticRecoveryPlace::Outside,
            .outside_eye_steadiness = 0.85,
            .azure_flute = true,
            //  Turn to face the camera at the bottom of the stairs.
            .walk_to_pokemon = {
                {DPAD_DOWN, 100ms, 500ms},
            },
            .beside_eye_box = {0.4839, 0.4491, 0.0115, 0.0250},
            .eye_steadiness = 0.85,
            //  Started early enough to run up the stairs and reach the dialogue box, which takes about 25 s,
            //  and then see several of Arceus's blinks, even if the most rolls were added on the way.
            .interaction = StaticInteraction::RunUp,
            .interact_ahead_seconds = 120,
            .watch_pokemon_eye = true,
            //  Only the lower part of the eye, since the white brow above it hides how little a blink changes.
            .pokemon_eye = {
                .iris = PokemonEyeLook::Iris::Red,
                .left = 8,
                .up = 6,
                .width = 18,
                .height = 17,
                .blink_threshold = 0.15,
            },
            //  All of Arceus's sway, with room to spare.
            .interacting_search_box = {0.500000, 0.037037, 0.062500, 0.101852},
            //  49 to 51 were seen, over 44 attempts.
            .interact_least_rolls = 40,
            .interact_most_rolls = 60,
            .start_advances = 84,
            .battle_gap_seconds = 1.8,
            .battle_gap_spread_seconds = 0.25,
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
