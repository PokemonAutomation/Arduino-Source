/*  Command Line Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Run the unit tests or the benchmarks from the command line, without launching the GUI.
 *
 *  How to run the unit tests:
 *  Launch the program with the argument "--command-line-test-mode", or set
 *  "20-GlobalSettings": {"COMMAND_LINE_TESTS": {"RUN": true}} in SerialPrograms-Settings.json.
 *
 *  How the tests work:
 *  - Each kind of test is a class inheriting `UnitTest` (Common/Cpp/TestRunners/UnitTest.h)
 *    that implements `run()` and returns a `UnitTestResult` (passed, failed with a message,
 *    skipped or out of memory).
 *  - Each test case is an instance of such a class, constructed with its test file path and
 *    the expected results, e.g.
 *      database.add<Test_SummaryReader_Numbers>("PokemonHome/SummaryScreen/squirtle_Shiny.png", 7, 700052, 1);
 *    Test files are loaded relative to `UNIT_TEST_RESOURCE_PATH()`, which finds the
 *    CommandLineTests repo (https://github.com/PokemonAutomation/CommandLineTests) next to
 *    the program.
 *  - Each module registers its test cases in an `add_tests_<Name>(UnitTestDatabase&)` function in
 *    SerialPrograms/Source/ComputerPrograms/ComputerPrograms_UnitTestRunner.cpp.
 *  - The tests are run in parallel by `UnitTestRunner` (Common/Cpp/TestRunners/ParallelUnitTestRunner.h),
 *    within memory and thread limits.
 *
 *  Capture card distortions:
 *  Pass "--augment-color-distortions" to run image tests with color distortion augmentation.
 *  Each `ImageUnitTest` then also runs on its images re-colored like a few extreme capture card
 *  setups, and fails if any of those runs fails. Its failure message names each failing setting, e.g.
 *      [Win-MYPIN] Error: ...
 *  This needs the CaptureCardCalibration/ folder of the CommandLineTests repo: if it can't be
 *  loaded, no test runs and the program returns 1. See SerialPrograms/Source/Tests/ImageUnitTest.h
 *  and Common/Cpp/TestRunners/TestImageDistortionManager.h.
 *
 *  Substring filter:
 *  Pass "--test-substring <value>" to only run the tests whose name contains <value> (case
 *  sensitive, the same matching as the GUI's "Run All Tests Containing This Substring" mode).
 *  Without it, all the tests are run. An empty value runs all the tests too.
 *
 *  The same tests can also be run from the GUI with the "Unit Test Runner" program, which can
 *  run a single test, the tests matching a substring, or all tests.
 *
 *  Benchmarks:
 *  A benchmark measures and logs how long some code takes. Benchmarks are a separate collection
 *  from the unit tests: neither "--command-line-test-mode" nor "--test-substring" runs them.
 *  - "--benchmark" runs all the benchmarks.
 *  - "--benchmark-substring <value>" only runs the benchmarks whose name contains <value> (case
 *    sensitive). An empty value runs all the benchmarks.
 *  Each option works alone. Combining either with "--command-line-test-mode" is an error.
 *  Benchmarks run one at a time, so run them on an otherwise idle machine, with an optimized build.
 *  A benchmark is also a `UnitTest` class. Each module registers its benchmarks in an
 *  `add_benchmarks_<Name>(UnitTestDatabase&)` function, which `make_BENCHMARKS_ALL()` in
 *  ComputerPrograms_BenchmarkRunner.cpp collects.
 *  The GUI program "Benchmark Runner" runs the same benchmarks and shows their times.
 */


#ifndef PokemonAutomation_Tests_CommandLineTests_H
#define PokemonAutomation_Tests_CommandLineTests_H


#include <string>


namespace PokemonAutomation{


//  Called by main() to run all the unit tests on command line, without launching any GUI.
//  This function is only called when GlobalSettings::COMMAND_LINE_TEST_MODE is true.
//  `augment_color_distortions` is set by the "--augment-color-distortions" argument: also run image tests
//  with color distortion augmentation, using the distortion data from the test repo.
//  `test_substring` is set by the "--test-substring <value>" argument: only run the tests whose name
//  contains that substring. An empty string runs all the tests.
//  Return 0 if all tests are passed, and 1 if any test failed or the distortion data can't be loaded.
int run_command_line_tests(bool augment_color_distortions, const std::string& test_substring);

//  Called by main() to run the benchmarks on command line, one at a time, without launching any GUI.
//  This function is only called when GlobalSettings::COMMAND_LINE_BENCHMARK_MODE is true.
//  `benchmark_substring` is set by the "--benchmark-substring <value>" argument: only run the
//  benchmarks whose name contains that substring. An empty string runs all the benchmarks.
//  Return 0 if no benchmark failed (also when none matches the substring), and 1 otherwise.
int run_command_line_benchmarks(const std::string& benchmark_substring);



}
#endif
