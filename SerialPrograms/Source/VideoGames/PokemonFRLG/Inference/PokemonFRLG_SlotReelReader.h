/*  Slot Reel Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Reads the three Game Corner slot reels (LeafGreen). Each reel is centred at GBA x = 80 + 40 * reel and its
 *  icons move down 8 px per frame, so every reel state (21 positions x 3 sub-steps) lies on an 8x8 cell grid.
 *  The reader averages the reel window into 8x8-cell colours and scores all 63 states against learned
 *  per-icon signatures (per-channel gain normalised, so moderate colour/brightness differences are tolerated).
 *
 *  A single frame can be ambiguous for reels 2 and 3 (their strips repeat short icon runs). Callers resolve
 *  that with tracking over time (see SlotMachineFarmer).
 */

#ifndef PokemonAutomation_PokemonFRLG_SlotReelReader_H
#define PokemonAutomation_PokemonFRLG_SlotReelReader_H

#include <stdint.h>
#include <array>
#include "PokemonFRLG_SlotMachineData.h"

namespace PokemonAutomation{
    class ImageViewRGB32;
namespace NintendoSwitch{
namespace PokemonFRLG{


//  state = 3 * pos - sub (mod 63). The visible rows of a reel at rest in state 3*pos show strip icons
//  pos+1, pos+2, pos+3 (top to bottom).
inline int slot_state_pos(int state){
    return ((state + 2) / 3) % SlotMachineData::REEL_LENGTH;
}
inline int slot_state_sub(int state){
    int pos = slot_state_pos(state);
    return (3 * pos - state + SlotMachineData::NUM_STATES) % SlotMachineData::NUM_STATES;
}
inline int slot_state_wrap(int state){
    int n = SlotMachineData::NUM_STATES;
    return ((state % n) + n) % n;
}


class SlotReelReader{
public:
    using Scores = std::array<double, SlotMachineData::NUM_STATES>;

    struct Read{
        int state = -1;
        double best = 0;
        double second = 0;
    };

    SlotReelReader();

    //  game: the GBA screen (the GAME_BOX region of the video frame), any resolution.
    Scores scores(const ImageViewRGB32& game, int reel) const;
    static Read best_of(const Scores& scores);
    Read read(const ImageViewRGB32& game, int reel) const;

    //  True if `state` is within `tolerance` (ratio) of the best score: i.e. a plausible reading.
    static bool is_candidate(const Scores& scores, int state, double tolerance = 1.05);

private:
    using Cells = std::array<std::array<std::array<float, 3>, SlotMachineData::CELL_COLS>, SlotMachineData::CELL_ROWS>;
    static Cells cells(const ImageViewRGB32& game, int reel);

    //  Expected cells for every reel and state.
    std::array<std::array<Cells, SlotMachineData::NUM_STATES>, 3> m_expected;
};


}
}
}
#endif
