/*  Unit Test Runner
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_ComputerPrograms_UnitTestRunner_H
#define PokemonAutomation_ComputerPrograms_UnitTestRunner_H

#include <atomic>
#include "Common/Cpp/TestRunners/ParallelUnitTestRunner.h"
#include "Common/Cpp/Options/BooleanCheckBoxOption.h"
#include "Common/Cpp/Options/StaticTextOption.h"
#include "Common/Cpp/Options/EnumDropdownOption.h"
#include "Common/Cpp/Options/StringOption.h"
#include "Common/Cpp/Options/TextEditOption.h"
#include "CommonTools/Options/StringSelectOption.h"
#include "ComputerPrograms/ComputerProgram.h"

namespace PokemonAutomation{
namespace ComputerPrograms{


class UnitTestRunner_Descriptor : public ComputerProgramDescriptor{
public:
    UnitTestRunner_Descriptor();

    class Stats;
    virtual std::unique_ptr<StatsTracker> make_stats() const override;
};



class UnitTestRunner
    : public ComputerProgramInstance
    , public PokemonAutomation::UnitTestRunner::Listener
    , public ConfigOption::Listener
{
public:
    using Descriptor = UnitTestRunner_Descriptor;

    ~UnitTestRunner();
    UnitTestRunner();

    virtual void program(ProgramEnvironment& env, CancellableScope& scope) override;


private:
    virtual void on_config_value_changed(void* object) override;

    virtual void on_test_finished(
        std::shared_ptr<const UnitTest> test,
        UnitTestResult result
    ) override;


private:
    StaticTextOption RESOURCE_LABEL;
    StringCell RESOURCE_PATH;

    enum class RunMode{
        RUN_ONE,
        RUN_SUBSTRING_MATCH,
        RUN_ALL,
    };
    EnumDropdownOption<RunMode> RUN_MODE;

    StaticTextOption SINGLE_TEST_LABEL;
    StringSelectCell SINGLE_TEST;

    StaticTextOption SUBSTRING_TEST_LABEL;
    StringCell SUBSTRING_TEST;

    //  When checked, will run each image test with additional recorded image augmentations
    //  to increase the test coverage on different capture card distortions.
    BooleanCheckBoxOption USE_IMAGE_DISTORTION_AUGMENTATIONS;

    TextEditOption TESTS_TO_RUN;
    TextEditOption PASSED_TESTS;
    TextEditOption FAILED_TESTS;

    ProgramEnvironment* m_env = nullptr;
    std::atomic<uint64_t> m_total_failed;
};



//  Runs the unit tests or the benchmarks for the command line, see Tests/CommandLineTests.h.
class CommandLineUnitTestRunner : public PokemonAutomation::UnitTestRunner::Listener{
public:
    CommandLineUnitTestRunner(Logger& logger)
        : m_logger(logger)
        , m_skipped_tests(0)
        , m_passed_tests(0)
        , m_failed_tests(0)
    {}

    //  Run the unit tests. Return true if any test failed.
    //  If `augment_color_distortions` is true, also run each image test under different color
    //  distortion augmentation to widen the test coverage, using the distortion data in the
    //  CaptureCardCalibration/ folder of the test repo. If that data can't be loaded, log the
    //  error and return true without running any test.
    //  If `test_substring` is not empty, only run the tests whose name contains that substring
    //  (case sensitive, the same matching as the GUI's "Run All Tests Containing This Substring"
    //  mode). If nothing matches, no test runs and a warning is logged.
    bool run(bool augment_color_distortions, const std::string& test_substring);

    //  Run the benchmarks, one at a time. Return true if any benchmark failed.
    //  If `benchmark_substring` is not empty, only run the benchmarks whose name contains that
    //  substring (case sensitive). If nothing matches, no benchmark runs and a warning is logged.
    bool run_benchmarks(const std::string& benchmark_substring);


private:
    //  Run the tests in `database` whose name contains `substring` (all of them if it is empty),
    //  then log a summary. Return true if any test failed.
    //  `log_name` sets whether the log says "test" or "benchmark".
    //  `max_threads` is the thread limit of the runner, 0 for the runner's default. With 1, the
    //  tests run one at a time.
    bool run_matching(
        const UnitTestDatabase& database, const std::string& substring,
        TestLogName log_name, size_t max_threads
    );

    virtual void on_test_finished(
        std::shared_ptr<const UnitTest> test,
        UnitTestResult result
    ) override;


private:
    Logger& m_logger;
    std::atomic<size_t> m_skipped_tests;
    std::atomic<size_t> m_passed_tests;
    std::atomic<size_t> m_failed_tests;
};




}
}
#endif
