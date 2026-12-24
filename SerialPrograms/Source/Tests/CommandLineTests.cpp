/*  Command Line Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */


#include <iostream>
#include "CommonFramework/ErrorReports/CrashBacktrace.h"
#include "CommonFramework/Logging/Logger.h"
#include "ComputerPrograms/ComputerPrograms_UnitTestRunner.h"

#include "CommandLineTests.h"

using std::cout;
using std::endl;

namespace PokemonAutomation{


//  Set up crash reports and stdout for a run without a GUI.
//  Called first by `run_command_line_tests()` and `run_command_line_benchmarks()`.
static void prepare_command_line_run(){
    install_crash_backtrace_handlers();
    //  Keep stdout line-buffered: when piped, stdio defaults to full
    //  buffering, and the last few KB of output - including the lines
    //  right before a crash - would otherwise be lost in the buffer. An
    //  explicit buffer size is required: with 0, MSVC's ucrt can end up with
    //  a zero-size buffer, which corrupts the next stdout write.
    setvbuf(stdout, nullptr, _IOLBF, 8192);
}


int run_command_line_tests(bool augment_color_distortions, const std::string& test_substring){
    prepare_command_line_run();
    if (test_substring.empty()){
        cout << "Running parallel unit tests..." << endl;
    }else{
        cout << "Running parallel unit tests matching substring \"" << test_substring << "\"..." << endl;
    }
    ComputerPrograms::CommandLineUnitTestRunner runner(global_logger_command_line());
    if (runner.run(augment_color_distortions, test_substring)){
        return 1;
    }
    cout << "Running parallel unit tests... Done!" << endl;
    return 0;
}


int run_command_line_benchmarks(const std::string& benchmark_substring){
    prepare_command_line_run();
    if (benchmark_substring.empty()){
        cout << "Running benchmarks..." << endl;
    }else{
        cout << "Running benchmarks matching substring \"" << benchmark_substring << "\"..." << endl;
    }
    ComputerPrograms::CommandLineUnitTestRunner runner(global_logger_command_line());
    if (runner.run_benchmarks(benchmark_substring)){
        return 1;
    }
    cout << "Running benchmarks... Done!" << endl;
    return 0;
}



}
