/*  Benchmark Runner
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  The GUI program that runs benchmarks, and the collection of all the benchmarks.
 *  To run them from the command line, see Tests/CommandLineTests.h.
 */

#ifndef PokemonAutomation_ComputerPrograms_BenchmarkRunner_H
#define PokemonAutomation_ComputerPrograms_BenchmarkRunner_H

#include "Common/Cpp/TestRunners/ParallelUnitTestRunner.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/TextEditOption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "ComputerPrograms/ComputerProgram.h"

namespace PokemonAutomation{
namespace ComputerPrograms{


//  Return the benchmarks of all the modules. Unit tests are in a separate collection.
const UnitTestDatabase& BENCHMARKS_ALL();

//  The thread limit to give a `UnitTestRunner` that runs benchmarks. Every benchmark claims at
//  least one thread, so this limit runs them one at a time, and no other benchmark competes with
//  the one being timed.
constexpr size_t BENCHMARK_MAX_THREADS = 1;


class BenchmarkRunner_Descriptor : public ComputerProgramDescriptor{
public:
    BenchmarkRunner_Descriptor();

    class Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};


//  Runs one benchmark, the benchmarks matching a substring, or all of them, and shows the
//  measured times.
class BenchmarkRunner
    : public ComputerProgramInstance
    , public PokemonAutomation::UnitTestRunner::Listener
    , public ConfigOption::Listener
{
public:
    using Descriptor = BenchmarkRunner_Descriptor;

    ~BenchmarkRunner();
    BenchmarkRunner();

    virtual void program(ProgramEnvironment& env, CancellableScope& scope) override;


private:
    //  Called when the user changes the run mode or the substring.
    virtual void on_config_value_changed(void* object) override;

    //  Called by the runner after each benchmark, to update the stats and `RESULTS`.
    virtual void on_test_finished(
        std::shared_ptr<const UnitTest> benchmark,
        UnitTestResult result
    ) override;

    //  Show only the options that the current run mode uses.
    void update_visibility();

    //  List the benchmarks matching the current substring in `BENCHMARKS_TO_RUN`.
    void update_benchmarks_to_run();


private:
    enum class RunMode{
        RUN_ONE,
        RUN_SUBSTRING_MATCH,
        RUN_ALL,
    };
    EnumDropdownOption<RunMode> RUN_MODE;

    StaticTextOption SINGLE_BENCHMARK_LABEL;
    StringSelectCell SINGLE_BENCHMARK;

    StaticTextOption SUBSTRING_LABEL;
    StringCell SUBSTRING;

    TextEditOption BENCHMARKS_TO_RUN;
    TextEditOption RESULTS;

    //  The environment of the current run, null when the program is not running.
    ProgramEnvironment* m_env = nullptr;
};


}
}
#endif
