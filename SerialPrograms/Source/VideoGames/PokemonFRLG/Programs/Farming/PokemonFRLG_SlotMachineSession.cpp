/*  Slot Machine Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  How it works
 *  ------------
 *  - All three reels advance one sub-step (8 px) per game frame from the same start frame, so while spinning
 *    reel r shows state S_r - F(t), where S_r is the state it rested in and F(t) = fps * (t - t0) counts frames
 *    since the spin started. Reel 1's window is never ambiguous, so its readings give F (mod 63); a robust fit
 *    of (video timestamp, F) gives t0 and the game's real frame rate. Reels 2/3 (whose windows can be
 *    ambiguous) are identified by scoring all their readings jointly against the fitted timeline.
 *  - A press is aimed so the game sees reel state 3n+1 (the middle of the 3-frame window in which the
 *    reel stops at position n). The press time is t0 + F/fps + offset; the offset absorbs capture, controller
 *    and game input latency and is self-calibrated from where reel 2 stops (on time, it stops on its target
 *    almost every time; late/early shows up as a consistent one-position error).
 *  - Targets come from a policy solved offline: press reel 1 at n0, then reel 2 at n1[d0], then reel 3 at
 *    n2[d0][d1], where d0/d1 are where the earlier reels stopped.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>
#include "VideoGames/PokemonFRLG/Inference/PokemonFRLG_SlotReelReader.h"
#include "PokemonFRLG_SlotMachineLogic.h"
#include "PokemonFRLG_SlotMachineSession.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace SlotMachineData;
using namespace SlotMachineLogic;


namespace{

std::string itos(int64_t x){
    return std::to_string(x);
}

//  Reads reel 0's rest state; throws if the reels can't be read.
int read_rest_state(SlotIO& io, const SlotReelReader& reader){
    for (int attempt = 0; attempt < 3; attempt++){
        io.next_frame();
        SlotReelReader::Read r0 = reader.read(io.game(), 0);
        if (slot_state_sub(r0.state) == 0 && r0.second >= r0.best * 1.5){
            io.log("Reel 1 at rest: state " + itos(r0.state), SlotLogLevel::INFO);
            return r0.state;
        }
        io.wait(1.0);
    }
    throw SlotError(
        "Could not read the slot reels. Sit at a slot machine (reels visible, betting phase) and check the Game Box."
    );
}

}   //  anonymous namespace


SlotSessionResult run_slot_session(
    SlotIO& io, const SlotReelReader& reader,
    SlotConfig config, double offset_ms, bool calibrate
){
    SlotSessionResult result;
    SlotStats& stats = result.stats;
    OffsetCalibrator calibrator;
    FrameRateEstimate frame_rate;

    //  Rest states of the reels (3 * stop position). Reel 1 is read directly; reels 2/3 are identified during
    //  each spin.
    int rest[3] = {read_rest_state(io, reader), -1, -1};

    {
        double normalized = normalize_offset_ms(offset_ms, INITIAL_FPS);
        if (std::lround(normalized) != std::lround(offset_ms)){
            io.log(
                "Press offset " + itos(std::lround(offset_ms)) + " ms is one or more reel turns away from the "
                "equivalent " + itos(std::lround(normalized)) + " ms; using that.",
                SlotLogLevel::CALIBRATION
            );
            offset_ms = normalized;
            io.offset_changed((int)std::lround(offset_ms));
        }
    }

    int64_t coins_estimate = config.start_coins;
    uint32_t consecutive_errors = 0;

    for (uint64_t spin = 0;; spin++){
        if (!io.begin_spin(config)){
            break;
        }
        if (config.num_spins != 0 && spin >= config.num_spins){
            break;
        }
        if (config.start_coins != 0 && coins_estimate >= config.stop_at_coins){
            io.log("Coin target reached (estimate " + itos(coins_estimate) + ").", SlotLogLevel::INFO);
            break;
        }

        const int aim = calibrate ? calibrator.aim_frames() : 0;

        //  ---- Bet 3 with Down; the game starts the spin by itself at 3. Detect the reels moving. ----
        PhaseFit fit(frame_rate.fps());
        std::vector<std::pair<double, SlotReelReader::Scores>> history[3];
        bool started = false;
        for (int attempt = 0; attempt < 12 && !started; attempt++){
            io.press(SlotButton::DOWN, 80);
            double until = io.now() + 0.4;
            while (io.now() < until){
                double t = io.next_frame();
                SlotReelReader::Read r0 = reader.read(io.game(), 0);
                if (r0.state != rest[0] && r0.second > r0.best * 1.2){
                    started = true;
                    fit.add_modular(t, slot_state_wrap(rest[0] - r0.state));
                    for (int r = 1; r < 3; r++){
                        history[r].emplace_back(t, reader.scores(io.game(), r));
                    }
                    break;
                }
            }
        }
        if (!started){
            stats.errors++;
            io.stats_changed(stats);
            throw SlotError("The reels did not start spinning after betting. Out of coins, or not in the betting phase?");
        }
        stats.spins++;
        stats.coins_bet += 3;
        coins_estimate -= 3;

        //  ---- Collect ~0.75 s of reel-1 readings for the phase fit. ----
        while (fit.size() < 45){
            double t = io.next_frame();
            SlotReelReader::Read r0 = reader.read(io.game(), 0);
            fit.add_modular(t, slot_state_wrap(rest[0] - r0.state));
            for (int r = 1; r < 3; r++){
                history[r].emplace_back(t, reader.scores(io.game(), r));
            }
        }
        if (!fit.fitted() || fit.inliers() < 25){
            stats.errors++;
            io.stats_changed(stats);
            throw SlotError(
                "Could not lock onto the spinning reels (" + itos((int64_t)fit.inliers()) + "/" +
                itos((int64_t)fit.size()) + " readings agree). Check the Game Box / video."
            );
        }
        //  Identify the rest states of reels 2/3 jointly.
        for (int r = 1; r < 3; r++){
            std::array<double, N> total{};
            for (const auto& item : history[r]){
                int f = (int)std::lround(fit.frames_at(item.first));
                for (int s = 0; s < N; s++){
                    total[s] += item.second[slot_state_wrap(s - f)];
                }
            }
            rest[r] = (int)(std::min_element(total.begin(), total.end()) - total.begin());
        }
        io.log(
            "Phase fit: " + std::to_string(fit.fps()) + " fps (" + itos((int64_t)fit.inliers()) + "/" +
            itos((int64_t)fit.size()) + " readings), rest states " + itos(rest[0]) + "/" + itos(rest[1]) + "/" +
            itos(rest[2]),
            SlotLogLevel::INFO
        );

        //  ---- Stop the reels one by one. ----
        int target[3] = {0, 0, 0};
        int stop[3] = {0, 0, 0};
        bool spin_failed = false;
        for (int r = 0; r < 3 && !spin_failed; r++){
            if (r == 0){
                target[r] = POLICY_N0;
            }else if (r == 1){
                target[r] = POLICY_N1[stop[0]];
            }else{
                target[r] = POLICY_N2[stop[0]][stop[1]];
            }
            const int want_state = slot_state_wrap(3 * target[r] + 1);

            bool stopped = false;
            for (int attempt = 0; attempt < 4 && !stopped; attempt++){
                //  Schedule the press for the next time the reel passes the target state, with the press itself
                //  (offset included) at least 0.3 s away.
                double now = io.now();
                int f_min = (int)std::ceil(fit.frames_at(now + 0.30 - offset_ms / 1000.0)) - aim;
                int f_target = f_min + slot_state_wrap((rest[r] - want_state) - f_min);
                double t_press = fit.time_of(f_target + aim) + offset_ms / 1000.0;
                io.press_at(SlotButton::A, t_press, 40);

                //  Watch the reel until it is at rest. A moving reel shows the predicted state rest - F(t); once
                //  stopped it shows a constant sub-0 state: the state it had when it stopped. Reels 2/3 have
                //  look-alike states 12 apart, so of the tied sub-0 readings take the one closest to the
                //  prediction at the first frame of the run (prediction error is about one state). A moving
                //  reel reads sub 0 only every third frame, at a different state each time, so 4 equal
                //  readings in a row mean it stopped.
                const int pressed_state = slot_state_wrap(rest[r] - f_target);
                int same = 0;
                int last_state = -1;
                const double give_up = t_press + 0.9;
                while (io.now() < give_up){
                    double t = io.next_frame();
                    SlotReelReader::Scores s = reader.scores(io.game(), r);
                    const int predicted = slot_state_wrap(rest[r] - (int)std::lround(fit.frames_at(t)));

                    //  Keep refining the phase fit with the next reel (still spinning, rest state known).
                    if (r + 1 < 3){
                        int q = r + 1;
                        SlotReelReader::Scores sq = reader.scores(io.game(), q);
                        int pred = slot_state_wrap(rest[q] - (int)std::lround(fit.frames_at(t)));
                        int chosen = -1;
                        int chosen_dist = 99;
                        for (int c = 0; c < N; c++){
                            if (SlotReelReader::is_candidate(sq, c) && circular_distance(c, pred) < chosen_dist){
                                chosen = c;
                                chosen_dist = circular_distance(c, pred);
                            }
                        }
                        if (chosen >= 0 && chosen_dist <= 2){
                            fit.add_modular(t, slot_state_wrap(rest[q] - chosen));
                        }
                    }

                    bool at_rest_reading = slot_state_sub(SlotReelReader::best_of(s).state) == 0;
                    if (at_rest_reading && last_state >= 0 && SlotReelReader::is_candidate(s, last_state)){
                        same++;
                    }else if (at_rest_reading){
                        //  New run: pick the tied sub-0 state nearest the prediction.
                        int best = -1;
                        int best_dist = 99;
                        for (int c = 0; c < N; c += 3){
                            if (SlotReelReader::is_candidate(s, c) && circular_distance(c, predicted) < best_dist){
                                best = c;
                                best_dist = circular_distance(c, predicted);
                            }
                        }
                        if (best >= 0 && best_dist > 4){
                            //  Far from the prediction (phase lost?): fall back to the first state reached
                            //  after the intended press.
                            best = -1;
                            best_dist = 99;
                            for (int c = 0; c < N; c += 3){
                                if (SlotReelReader::is_candidate(s, c) && slot_state_wrap(pressed_state - c) < best_dist){
                                    best = c;
                                    best_dist = slot_state_wrap(pressed_state - c);
                                }
                            }
                        }
                        last_state = best;
                        same = best >= 0 ? 1 : 0;
                    }else{
                        last_state = -1;
                        same = 0;
                    }
                    if (same >= 4){
                        stopped = true;
                        break;
                    }
                }
                if (!stopped){
                    stats.missed++;
                    io.stats_changed(stats);
                    io.log("Reel " + itos(r + 1) + " did not stop where expected; retrying.", SlotLogLevel::WARNING);
                    continue;
                }
                stop[r] = last_state / 3;
                rest[r] = last_state;
                //  States travelled after the intended press: normally 0..12 (stop offset 0..4 positions).
                //  One position early/late gives -3 / +15 (calibration probes do that on purpose); warn only
                //  beyond that, where the press timing itself is clearly off.
                int travelled = slot_state_wrap(pressed_state - last_state);
                if (travelled > N / 2){
                    travelled -= N;
                }
                if (travelled < -4 || travelled > 16){
                    io.log(
                        "Reel " + itos(r + 1) + " stopped " + itos(travelled) +
                        " frames away from the intended press (expected 0 to 12): press timing is off.",
                        SlotLogLevel::WARNING
                    );
                }
                if (config.save_debug_frames){
                    io.save_frame(itos((int64_t)spin) + "-reel" + itos(r + 1));
                }
            }
            if (!stopped){
                spin_failed = true;
            }
        }

        if (spin_failed){
            stats.errors++;
            io.stats_changed(stats);
            if (++consecutive_errors >= 3){
                throw SlotError("Could not stop/read the reels 3 times in a row.");
            }
            //  Let the machine finish whatever it is doing, then re-read reel 1's rest state.
            double until = io.now() + 3.0;
            while (io.now() < until){
                io.press(SlotButton::A, 80);
                io.wait(0.08);
            }
            io.wait(2.0);
            rest[0] = read_rest_state(io, reader);
            rest[1] = rest[2] = -1;
            continue;
        }
        consecutive_errors = 0;

        //  The whole spin's readings span several seconds: good for the session's frame rate.
        frame_rate.add(fit);

        //  ---- Result, stats, calibration. ----
        int coins = slot_payout(stop);
        int k1 = wrap21(target[1] - stop[1]);
        int k2 = wrap21(target[2] - stop[2]);
        if (k1 != 0){
            stats.off_target++;
        }
        io.log(
            "Spin " + itos((int64_t)spin + 1) + ": targets " + itos(target[0]) + "/" + itos(target[1]) + "/" +
            itos(target[2]) + ", stops " + itos(stop[0]) + "/" + itos(stop[1]) + "/" + itos(stop[2]) +
            ", reel2 k=" + itos(k1) + ", reel3 k=" + itos(k2) + ", payout " + itos(coins) + ", offset " +
            itos(std::lround(offset_ms)) + " ms" + (aim != 0 ? ", aim " + itos(aim) : ""),
            coins > 0 ? SlotLogLevel::WIN : SlotLogLevel::RESULT
        );
        if (coins > 0){
            stats.wins++;
            stats.coins_won += (uint64_t)coins;
            coins_estimate += coins;
            if (coins >= 300){
                stats.jackpots++;
            }
        }
        if (calibrate){
            int correction_frames = calibrator.report(k1);
            if (correction_frames != 0){
                offset_ms = normalize_offset_ms(offset_ms + correction_frames * 1000.0 / fit.fps(), fit.fps());
                io.log("Calibration: offset now " + itos(std::lround(offset_ms)) + " ms.", SlotLogLevel::CALIBRATION);
                io.offset_changed((int)std::lround(offset_ms));
            }
        }
        io.stats_changed(stats);

        //  ---- Payout animation. ----
        if (coins > 0 && config.fast_payout){
            //  START pays out everything at once, but only after the win fanfare (250 frames for the two big wins,
            //  150 for the others). Tap it from just before the fanfare ends; bets are accepted right after.
            const double fanfare = coins >= 100 ? 4.17 : 2.50;
            io.wait(fanfare - 0.15);
            double until = io.now() + 0.75;
            while (io.now() < until){
                io.press(SlotButton::A_PLUS, 50);
                io.wait(0.05);
            }
            io.wait(0.25);
        }else if (coins > 0){
            io.wait(coins >= 100 ? 50.0 : 4.0);
        }else{
            io.wait(0.7);
        }
    }

    result.offset_ms = offset_ms;
    result.coins_estimate = coins_estimate;
    return result;
}


}
}
}
