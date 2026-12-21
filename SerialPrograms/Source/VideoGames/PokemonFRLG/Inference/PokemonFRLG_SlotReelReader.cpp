/*  Slot Reel Reader
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include "CommonFramework/ImageTypes/ImageViewRGB32.h"
#include "PokemonFRLG_SlotReelReader.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace SlotMachineData;


SlotReelReader::SlotReelReader(){
    for (int reel = 0; reel < 3; reel++){
        for (int state = 0; state < NUM_STATES; state++){
            int pos = slot_state_pos(state);
            int sub = slot_state_sub(state);
            Cells& e = m_expected[reel][state];
            for (int m = 0; m < CELL_ROWS; m++){
                //  Icon k of the strip is drawn with its top at y = 32 + 24 * (k - pos) + 8 * sub.
                int q = 3 + m - sub;
                int k = pos + q / 3;
                int third = q % 3;
                int icon = REELS[reel][k % REEL_LENGTH];
                for (int c = 0; c < CELL_COLS; c++){
                    for (int ch = 0; ch < 3; ch++){
                        e[m][c][ch] = SIGNATURES[m][icon][third][c][ch];
                    }
                }
            }
        }
    }
}

SlotReelReader::Cells SlotReelReader::cells(const ImageViewRGB32& game, int reel){
    Cells out{};
    const size_t width = game.width();
    const size_t height = game.height();
    const int x_left = 80 + 40 * reel - 16;
    for (int m = 0; m < CELL_ROWS; m++){
        size_t y0 = (size_t)(WINDOW_Y + CELL * m) * height / 160;
        size_t y1 = (size_t)(WINDOW_Y + CELL * (m + 1)) * height / 160;
        for (int c = 0; c < CELL_COLS; c++){
            size_t x0 = (size_t)(x_left + CELL * c) * width / 240;
            size_t x1 = (size_t)(x_left + CELL * (c + 1)) * width / 240;
            uint64_t sum[3] = {0, 0, 0};
            uint64_t count = 0;
            for (size_t y = y0; y < y1 && y < height; y++){
                for (size_t x = x0; x < x1 && x < width; x++){
                    uint32_t p = game.pixel(x, y);
                    sum[0] += (p >> 16) & 0xff;
                    sum[1] += (p >> 8) & 0xff;
                    sum[2] += p & 0xff;
                    count++;
                }
            }
            if (count == 0){
                count = 1;
            }
            for (int ch = 0; ch < 3; ch++){
                out[m][c][ch] = (float)((double)sum[ch] / (double)count);
            }
        }
    }
    return out;
}

SlotReelReader::Scores SlotReelReader::scores(const ImageViewRGB32& game, int reel) const{
    Cells obs = cells(game, reel);
    Scores out{};
    for (int state = 0; state < NUM_STATES; state++){
        const Cells& e = m_expected[reel][state];
        //  Per-channel least-squares gain, then mean squared residual.
        double ab[3] = {0, 0, 0};
        double bb[3] = {0, 0, 0};
        for (int m = 0; m < CELL_ROWS; m++){
            for (int c = 0; c < CELL_COLS; c++){
                for (int ch = 0; ch < 3; ch++){
                    ab[ch] += (double)obs[m][c][ch] * e[m][c][ch];
                    bb[ch] += (double)e[m][c][ch] * e[m][c][ch];
                }
            }
        }
        double gain[3];
        for (int ch = 0; ch < 3; ch++){
            gain[ch] = ab[ch] / std::max(bb[ch], 1e-6);
        }
        double err = 0;
        for (int m = 0; m < CELL_ROWS; m++){
            for (int c = 0; c < CELL_COLS; c++){
                for (int ch = 0; ch < 3; ch++){
                    double d = obs[m][c][ch] - e[m][c][ch] * gain[ch];
                    err += d * d;
                }
            }
        }
        out[state] = err / (CELL_ROWS * CELL_COLS * 3);
    }
    return out;
}

SlotReelReader::Read SlotReelReader::best_of(const Scores& scores){
    Read ret;
    ret.best = 1e300;
    ret.second = 1e300;
    for (int state = 0; state < NUM_STATES; state++){
        double s = scores[state];
        if (s < ret.best){
            ret.second = ret.best;
            ret.best = s;
            ret.state = state;
        }else if (s < ret.second){
            ret.second = s;
        }
    }
    return ret;
}

SlotReelReader::Read SlotReelReader::read(const ImageViewRGB32& game, int reel) const{
    return best_of(scores(game, reel));
}

bool SlotReelReader::is_candidate(const Scores& scores, int state, double tolerance){
    double best = *std::min_element(scores.begin(), scores.end());
    return scores[state] <= best * tolerance + 1e-9;
}


}
}
}
