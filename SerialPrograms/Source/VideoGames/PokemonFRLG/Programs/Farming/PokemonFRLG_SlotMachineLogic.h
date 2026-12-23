/*  Slot Machine Logic
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Pure C++ pieces of the Slot Machine Farmer (no Qt / framework dependencies): payout rules, the reel phase fit
 *  and the press-offset calibrator.
 */

#ifndef PokemonAutomation_PokemonFRLG_SlotMachineLogic_H
#define PokemonAutomation_PokemonFRLG_SlotMachineLogic_H

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include "VideoGames/PokemonFRLG/Inference/PokemonFRLG_SlotMachineData.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{
namespace SlotMachineLogic{

using namespace SlotMachineData;

inline int state_wrap(int state){
    return ((state % NUM_STATES) + NUM_STATES) % NUM_STATES;
}

constexpr int N = NUM_STATES;
//  Starting guess for the game's frame rate; refined from the reel readings during the session.
//  The Switch release runs at about 60.0 fps (GBA hardware: 59.7275).
constexpr double INITIAL_FPS = 60.0;

inline int wrap21(int x){
    return ((x % REEL_LENGTH) + REEL_LENGTH) % REEL_LENGTH;
}
inline int circular_distance(int a, int b){
    int d = state_wrap(a - b);
    return std::min(d, N - d);
}

//  Press offsets one reel turn (63 frames) apart give the same presses, so keep the offset in one turn's
//  range: [-turn + 150 ms, 150 ms). Real latencies are negative offsets well inside that.
inline double normalize_offset_ms(double offset_ms, double fps){
    const double turn_ms = NUM_STATES * 1000.0 / fps;
    while (offset_ms >= 150.0){
        offset_ms -= turn_ms;
    }
    while (offset_ms < 150.0 - turn_ms){
        offset_ms += turn_ms;
    }
    return offset_ms;
}

//  Coins paid at bet 3 (all five lines).
inline int slot_payout(const int stop[3]){
    //  Payout ranks: 0 none, 1 cherry2, 2 cherry3, 3 magnemite/shellder, 4 pikachu/psyduck, 5 rocket, 6 seven
    static const int PAYOUT[7] = {0, 2, 6, 8, 15, 100, 300};
    static const int LINES[5][3] = {{0, 4, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {2, 4, 6}};
    int visible[9];
    for (int r = 0; r < 3; r++){
        for (int i = 0; i < 3; i++){
            visible[r * 3 + i] = REELS[r][(stop[r] + 1 + i) % REEL_LENGTH];
        }
    }
    int coins = 0;
    for (const auto& line : LINES){
        int a = visible[line[0]];
        int b = visible[line[1]];
        int c = visible[line[2]];
        int rank = 0;
        if (a == 4){            //  cherries in column 1
            rank = b == 4 ? 2 : 1;
        }else if (a == b && b == c){
            switch (a){
            case 0: rank = 6; break;
            case 1: rank = 5; break;
            case 2: case 3: rank = 4; break;
            case 5: case 6: rank = 3; break;
            default: rank = 1; break;
            }
        }
        coins += PAYOUT[rank];
    }
    return coins;
}


//  Fits F(t) = fps * (t - t0) from readings of F modulo 63 (reel states), robust to misreads: the line is
//  chosen by consensus, readings are unwrapped against it, and only agreeing readings are fitted.
//  The 60 Hz capture aliases with the game's ~60 fps, so one spin's slope is only good to about +-0.3 fps.
//  The fit keeps the slope at the session's frame rate (FrameRateEstimate) and fits only the intercept;
//  the spin's own slope is reported separately (slope_estimate) to refine that estimate.
class PhaseFit{
public:
    static constexpr double SLOPE_SPAN = 2.0;

    explicit PhaseFit(double prior_fps = INITIAL_FPS)
        : m_prior(prior_fps)
        , m_fps(prior_fps)
    {}

    size_t size() const{
        return m_t.size();
    }
    size_t inliers() const{
        return m_inliers;
    }
    bool fitted() const{
        return m_fitted;
    }
    //  Least-squares slope of the inliers once they span SLOPE_SPAN seconds (0 if not available).
    double slope_estimate() const{
        return m_slope_estimate;
    }
    double span() const{
        return m_t.empty() ? 0 : m_t.back() - m_t.front();
    }
    double fps() const{
        return m_fps;
    }
    double t0() const{
        return m_t0;
    }
    double frames_at(double t) const{
        return m_fps * (t - m_t0);
    }
    double time_of(double frames) const{
        return m_t0 + frames / m_fps;
    }

    void add_modular(double t, int f_mod){
        m_t.push_back(t);
        m_mod.push_back(f_mod);
        if (m_t.size() >= 8){
            refit();
        }
    }

private:
    //  Signed residual of a modular reading against a line value, in [-31.5, 31.5).
    static double residual(int f_mod, double line){
        double r = std::fmod(f_mod - line, (double)N);
        if (r < -N / 2.0){
            r += N;
        }
        if (r >= N / 2.0){
            r -= N;
        }
        return r;
    }

    void refit(){
        const size_t n = m_t.size();
        const double slope = m_prior;

        //  Consensus intercept at the current slope. Candidates: the most recent 64 readings.
        double best_c = 0;
        size_t best_count = 0;
        for (size_t i = (n > 64 ? n - 64 : 0); i < n; i++){
            double c = m_mod[i] - slope * m_t[i];
            size_t count = 0;
            for (size_t j = 0; j < n; j++){
                if (std::abs(residual(m_mod[j], slope * m_t[j] + c)) < 2.0){
                    count++;
                }
            }
            if (count > best_count){
                best_count = count;
                best_c = c;
            }
        }
        if (best_count < 6){
            return;
        }

        //  Unwrap against the consensus line.
        std::vector<double> f(n);
        for (size_t j = 0; j < n; j++){
            double line = slope * m_t[j] + best_c;
            f[j] = line + residual(m_mod[j], line);
        }

        //  Intercept at the prior slope from the inliers (twice, tightening); also the free slope for the
        //  session estimate. Time is centred for numerical stability.
        const double tc = m_t[n / 2];
        double fit_c = best_c;
        double threshold = 2.0;
        size_t used = 0;
        double t_min = 1e300, t_max = -1e300;
        double cnt = 0, st = 0, sf = 0, stt = 0, stf = 0;
        for (int pass = 0; pass < 2; pass++){
            cnt = st = sf = stt = stf = 0;
            double sr = 0;
            t_min = 1e300;
            t_max = -1e300;
            for (size_t j = 0; j < n; j++){
                if (std::abs(f[j] - (slope * m_t[j] + fit_c)) >= threshold){
                    continue;
                }
                double t = m_t[j] - tc;
                cnt += 1;
                st += t;
                sf += f[j];
                stt += t * t;
                stf += t * f[j];
                sr += f[j] - slope * m_t[j];
                t_min = std::min(t_min, m_t[j]);
                t_max = std::max(t_max, m_t[j]);
            }
            if (cnt < 6){
                return;
            }
            used = (size_t)cnt;
            fit_c = sr / cnt;
            threshold = 1.5;
        }
        m_slope_estimate = 0;
        if (t_max - t_min >= SLOPE_SPAN){
            double den = cnt * stt - st * st;
            if (den > 1e-9){
                double s = (cnt * stf - st * sf) / den;
                if (s > m_prior * 0.985 && s < m_prior * 1.015){
                    m_slope_estimate = s;
                }
            }
        }
        m_inliers = used;
        m_fps = slope;
        m_t0 = -fit_c / slope;
        m_fitted = true;
    }

    double m_prior;
    std::vector<double> m_t;
    std::vector<int> m_mod;
    size_t m_inliers = 0;
    bool m_fitted = false;
    double m_slope_estimate = 0;
    double m_fps;
    double m_t0 = 0;
};


//  The game's frame rate over the session: mean of the per-spin slope estimates, ignoring gross outliers.
//  (Not a median or trimmed mean: the per-spin distribution is skewed by capture aliasing.)
class FrameRateEstimate{
public:
    double fps() const{
        if (m_samples.empty()){
            return INITIAL_FPS;
        }
        std::vector<double> v = m_samples;
        std::sort(v.begin(), v.end());
        double median = v[v.size() / 2];
        double sum = 0, count = 0;
        for (double x : v){
            if (std::abs(x - median) < 0.5){
                sum += x;
                count += 1;
            }
        }
        return sum / count;
    }
    size_t samples() const{
        return m_samples.size();
    }
    void add(const PhaseFit& fit){
        if (fit.slope_estimate() <= 0 || fit.inliers() < 60){
            return;
        }
        m_samples.push_back(fit.slope_estimate());
        if (m_samples.size() > 200){
            m_samples.erase(m_samples.begin());
        }
    }

private:
    std::vector<double> m_samples;
};


//  Press-offset calibration from where reel 2 stops relative to its target.
//  k = (target - stop) mod 21: 0 = on time, 1..10 = late by k positions, 11..20 = early by 21-k positions.
class OffsetCalibrator{
public:
    enum class Phase{ COARSE, FINE, DONE };

    Phase phase() const{
        return m_phase;
    }
    //  Extra aim (in frames) to use for the next spin.
    int aim_frames() const{
        if (m_phase != Phase::FINE){
            return 0;
        }
        return (m_count % 2 == 0) ? -1 : +1;
    }

    //  Returns the correction to apply to the offset, in frames (0 = none).
    int report(int k){
        switch (m_phase){
        case Phase::COARSE:{
            m_coarse.push_back(k);
            if (m_coarse.size() < 5){
                return 0;
            }
            int mode = mode_of(m_coarse);
            m_coarse.clear();
            if (mode == 0){
                m_phase = Phase::FINE;
                m_count = 0;
                m_minus.clear();
                m_plus.clear();
                return 0;
            }
            return mode <= 10 ? -3 * mode : 3 * (REEL_LENGTH - mode);
        }
        case Phase::FINE:{
            (m_count % 2 == 0 ? m_minus : m_plus).push_back(k);
            m_count++;
            if (m_count < 8){
                return 0;
            }
            int mode_minus = mode_of(m_minus);
            int mode_plus = mode_of(m_plus);
            m_count = 0;
            m_minus.clear();
            m_plus.clear();
            int correction = 0;
            if (mode_plus != 0){
                correction -= 1;
            }
            if (mode_minus != 0){
                correction += 1;
            }
            if (correction == 0 || ++m_fine_rounds >= 4){
                m_phase = Phase::DONE;
            }
            return correction;
        }
        case Phase::DONE:{
            //  Keep servoing: on time, reel 2 essentially never stops one position past (k = 1) or before
            //  (k = 20) its target, so an excess of either means the presses sit near one edge of the window.
            if (k == 1){
                m_late++;
            }else if (k == REEL_LENGTH - 1){
                m_early++;
            }
            if (m_late >= m_early + 2){
                m_late = m_early = 0;
                m_watch.clear();
                return -1;
            }
            if (m_early >= m_late + 2){
                m_late = m_early = 0;
                m_watch.clear();
                return +1;
            }
            if (++m_servo_spins >= 30){
                m_servo_spins = 0;
                m_late = m_early = 0;
            }
            //  And if the last 12 spins say we drifted by whole positions, go back to coarse.
            m_watch.push_back(k);
            if (m_watch.size() < 12){
                return 0;
            }
            int mode = mode_of(m_watch);
            m_watch.clear();
            if (mode == 0){
                return 0;
            }
            m_phase = Phase::COARSE;
            m_fine_rounds = 0;
            return mode <= 10 ? -3 * mode : 3 * (REEL_LENGTH - mode);
        }
        }
        return 0;
    }

private:
    static int mode_of(const std::vector<int>& v){
        std::map<int, int> count;
        for (int x : v){
            count[x]++;
        }
        int best = 0, best_count = -1;
        for (const auto& item : count){
            if (item.second > best_count){
                best = item.first;
                best_count = item.second;
            }
        }
        return best;
    }

    Phase m_phase = Phase::COARSE;
    int m_count = 0;
    int m_fine_rounds = 0;
    int m_late = 0;
    int m_early = 0;
    int m_servo_spins = 0;
    std::vector<int> m_coarse, m_minus, m_plus, m_watch;
};


}
}
}
}
#endif
