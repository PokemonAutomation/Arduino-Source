/*  Video Latency Benchmark
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      Measures the time from issuing a button press to the first video frame
 *      that differs from the still screen by more than its noise. The result
 *      includes the controller link and the game's response, so it is for
 *      comparing video backends and capture setups, not an absolute latency.
 *
 */

#ifndef PokemonAutomation_NintendoSwitch_VideoLatencyBenchmark_H
#define PokemonAutomation_NintendoSwitch_VideoLatencyBenchmark_H

#include "Common/Cpp/Options/SimpleIntegerOption.h"
#include "NintendoSwitch/NintendoSwitch_SingleSwitchProgram.h"

namespace PokemonAutomation{
namespace NintendoSwitch{


class VideoLatencyBenchmark_Descriptor : public SingleSwitchProgramDescriptor{
public:
    VideoLatencyBenchmark_Descriptor();
};


class VideoLatencyBenchmark : public SingleSwitchProgramInstance{
public:
    using Descriptor = VideoLatencyBenchmark_Descriptor;
    VideoLatencyBenchmark();

    virtual void program(SingleSwitchProgramEnvironment& env, ProControllerContext& context) override;

private:
    SimpleIntegerOption<uint16_t> ITERATIONS;
};



}
}
#endif
