/*  Slot Machine Farmer Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>
#include "Common/Cpp/TestRunners/UnitTest.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "Tests/ImageUnitTest.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Settings.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Tests.h"
#include "VideoGames/PokemonFRLG/Inference/PokemonFRLG_SlotReelReader.h"
#include "PokemonFRLG_SlotMachineLogic.h"
#include "PokemonFRLG_SlotMachineFarmer_Tests.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonFRLG{

using namespace SlotMachineLogic;


//  Switch screenshots taken right after a reel stopped. `stopped_reels` reels (from the left) are at rest;
//  the golden file lists their stop positions, one per line.
class Test_SlotReelReader : public ImageUnitTest{
public:
    Test_SlotReelReader(const std::string& image, int stopped_reels)
        : ImageUnitTest("PokemonFRLG::SlotReelReader - " + image, {image})
        , m_stopped_reels(stopped_reels)
    {}

    virtual UnitTestResult run_on_images(
        Logger& logger, CancellableScope& scope,
        const std::vector<ImageRGB32>& images
    ) const override{
        ImageViewRGB32 game = extract_box_reference(images[0], GameSettings::instance().GAME_BOX);
        SlotReelReader reader;
        std::vector<std::string> labels;
        std::vector<std::string> values;
        for (int r = 0; r < m_stopped_reels; r++){
            int state = reader.read(game, r).state;
            std::string value = std::to_string(slot_state_pos(state));
            if (slot_state_sub(state) != 0){
                value += "+" + std::to_string(slot_state_sub(state));   //  a reel at rest is never mid-step
            }
            labels.emplace_back("reel" + std::to_string(r + 1));
            values.emplace_back(std::move(value));
        }
        return check_against_golden_file(UNIT_TEST_RESOURCE_PATH() + image_paths()[0], labels, values);
    }

private:
    int m_stopped_reels;
};


//  Payouts at bet 3 as reported by the game on a Switch.
class Test_SlotMachine_Payout : public UnitTest{
public:
    Test_SlotMachine_Payout() : UnitTest("PokemonFRLG::SlotMachine_Payout") {}

    virtual UnitTestResult run(Logger&, CancellableScope&) const override{
        struct Case{
            int stop[3];
            int coins;
        };
        static const Case CASES[] = {
            {{20, 11, 20}, 308},
            {{19, 19, 19}, 300},
            {{18,  9, 18}, 300},
            {{16,  2, 18}, 100},
            {{19,  0, 19},  15},
            {{20, 11, 19},   8},
            {{ 0, 12, 18},   6},
            {{ 0, 11,  1},   2},
            {{18,  9, 17},   0},
            {{16,  1, 20},   0},
            {{17,  2,  0},   0},
            {{19,  0,  0},   0},
        };
        for (const Case& c : CASES){
            int coins = slot_payout(c.stop);
            if (coins != c.coins){
                return "Stops " + std::to_string(c.stop[0]) + "/" + std::to_string(c.stop[1]) + "/" +
                    std::to_string(c.stop[2]) + ": expected " + std::to_string(c.coins) +
                    " coins, got " + std::to_string(coins) + ".";
            }
        }
        return true;
    }
};


//  Feeds PhaseFit with reel states as the program sees them: a 60 Hz capture of the latest game frame,
//  timestamp jitter, dropped frames and occasional misreads.
static void feed_phase_fit(PhaseFit& fit, std::mt19937& rng, double fps, double start, int rest, double t_from, double t_to){
    std::normal_distribution<double> jitter(0, 0.002);
    std::uniform_real_distribution<double> u01(0, 1);
    for (double t = std::ceil(t_from * 60) / 60; t < t_to; t += 1 / 60.0){
        if (u01(rng) < 0.1){
            continue;
        }
        int frame = (int)std::floor((t - start) * fps);
        int shown = state_wrap(rest - frame);
        if (u01(rng) < 0.03){
            shown = state_wrap(shown + 17);
        }
        fit.add_modular(t + jitter(rng), state_wrap(rest - shown));
    }
}

//  The session frame rate is learned from whole spins, and a short fit at that rate predicts the reel
//  3 s ahead to within a fraction of a frame (a press window is 3 frames wide).
class Test_SlotMachine_PhaseFit : public UnitTest{
public:
    Test_SlotMachine_PhaseFit() : UnitTest("PokemonFRLG::SlotMachine_PhaseFit") {}

    virtual UnitTestResult run(Logger& logger, CancellableScope&) const override{
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> u01(0, 1);
        const int runs = 200;
        int good = 0;
        double worst_fps_error = 0;
        for (int run = 0; run < runs; run++){
            double fps = (run % 2 == 0) ? 60.0 : 59.7275 + (u01(rng) - 0.5) * 0.4;
            FrameRateEstimate estimate;
            for (int spin = 0; spin < 15; spin++){
                double start = 10.0 * spin + u01(rng) * 0.02;
                PhaseFit fit(estimate.fps());
                feed_phase_fit(fit, rng, fps, start, (int)(u01(rng) * 63), start + 0.01, start + 3.2);
                estimate.add(fit);
            }
            worst_fps_error = std::max(worst_fps_error, std::abs(estimate.fps() - fps));

            double start = 200.0 + u01(rng) * 0.02;
            PhaseFit fit(estimate.fps());
            feed_phase_fit(fit, rng, fps, start, (int)(u01(rng) * 63), start + 0.01, start + 0.76);
            double t = start + 3.76;
            double truth = (t - start) * fps - 0.5;     //  frame shown, on average over the capture phase
            double base = fit.frames_at(start + 0.01) - (0.01 * fps - 0.5);
            double error = std::fmod(fit.frames_at(t) - base - truth + 63 * 100 + 31.5, 63.0) - 31.5;
            good += std::abs(error) < 0.6 ? 1 : 0;
        }
        logger.log(
            "Phase fit: " + std::to_string(good) + "/" + std::to_string(runs) +
            " predictions within 0.6 frame, worst frame rate error " + std::to_string(worst_fps_error)
        );
        if (good < runs * 9 / 10){
            return "Only " + std::to_string(good) + "/" + std::to_string(runs) + " predictions within 0.6 frame.";
        }
        if (worst_fps_error > 0.2){
            return "Frame rate estimate off by " + std::to_string(worst_fps_error) + " fps.";
        }
        return true;
    }
};


//  OffsetCalibrator converges from a wrong press offset. Simulated reel 2: it stops on target when the
//  press lands within the 3-frame window, one position later per 3 frames late, and occasionally slips.
//  Starts from the default offset, and from anywhere in the option's range (-1000..1000 ms). Offsets one reel
//  turn apart are equivalent, so the error is measured modulo a turn; the offset must stay normalized.
class Test_SlotMachine_Calibrator : public UnitTest{
public:
    Test_SlotMachine_Calibrator() : UnitTest("PokemonFRLG::SlotMachine_Calibrator") {}

    virtual UnitTestResult run(Logger& logger, CancellableScope&) const override{
        std::mt19937 rng(11);
        std::uniform_real_distribution<double> u01(0, 1);
        const double fps = 60.0;
        const double frame_ms = 1000.0 / fps;
        const double turn_frames = NUM_STATES;
        const int runs = 200;
        for (int scenario = 0; scenario < 2; scenario++){
            int converged = 0;
            for (int run = 0; run < runs; run++){
                double true_offset = -180.0 + u01(rng) * 200;
                double offset = scenario == 0 ? -100.0 : -1000.0 + u01(rng) * 2000;
                offset = normalize_offset_ms(offset, fps);
                OffsetCalibrator calibrator;
                bool in_range = true;
                for (int spin = 0; spin < 120 && calibrator.phase() != OffsetCalibrator::Phase::DONE; spin++){
                    double error_frames = (offset - true_offset) / frame_ms + calibrator.aim_frames();
                    int k = (int)std::floor((error_frames + 1.5) / 3.0);
                    if (u01(rng) < 0.05){
                        k += 1 + (int)(u01(rng) * 3);
                    }
                    offset = normalize_offset_ms(offset + calibrator.report(wrap21(k)) * frame_ms, fps);
                    if (offset >= 150.0 || offset < 150.0 - turn_frames * frame_ms){
                        in_range = false;
                    }
                }
                double final_error = std::abs(std::remainder((offset - true_offset) / frame_ms, turn_frames));
                if (calibrator.phase() == OffsetCalibrator::Phase::DONE && final_error <= 1.0 && in_range){
                    converged++;
                }
            }
            const std::string name = scenario == 0 ? "default start" : "start anywhere in -1000..1000 ms";
            logger.log("Calibrator, " + name + ": " + std::to_string(converged) + "/" + std::to_string(runs) + " runs within 1 frame");
            if (converged < runs * 9 / 10){
                return "Calibrator, " + name + ": only " + std::to_string(converged) + "/" + std::to_string(runs) + " converged.";
            }
        }
        return true;
    }
};


void add_tests_SlotMachineFarmer(UnitTestDatabase& database){
    database.add<Test_SlotMachine_Payout>();
    database.add<Test_SlotMachine_PhaseFit>();
    database.add<Test_SlotMachine_Calibrator>();
    for (const char* spin : {"jackpot", "loss"}){
        for (int reels = 1; reels <= 3; reels++){
            database.add<Test_SlotReelReader>(
                std::string("PokemonFRLG/SlotReelReader/") + spin + "_reel" + std::to_string(reels) + ".png",
                reels
            );
        }
    }
}


}
}
}
