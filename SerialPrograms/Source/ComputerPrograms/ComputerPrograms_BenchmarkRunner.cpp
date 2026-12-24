/*  Benchmark Runner
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <atomic>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/ScopeExit.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "Kernels/Kernels_Tests.h"
#include "ComputerPrograms_BenchmarkRunner.h"

namespace PokemonAutomation{
namespace ComputerPrograms{

namespace{

//  Collect the benchmarks of all the modules. Add each module's benchmarks here.
UnitTestDatabase make_BENCHMARKS_ALL(){
    UnitTestDatabase ret;

    Kernels::add_benchmarks(ret);

    return ret;
}

//  Return the names of all the benchmarks, for the dropdown of the "Run One Benchmark" mode.
const std::shared_ptr<const StringSelectDatabase>& BENCHMARK_SELECT_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> select_database = []{
        std::shared_ptr<StringSelectDatabase> ret = std::make_shared<StringSelectDatabase>();
        for (const auto& item : BENCHMARKS_ALL()){
            ret->add_entry(StringSelectEntry(item.first, item.first));
        }
        return ret;
    }();
    return select_database;
}

}

const UnitTestDatabase& BENCHMARKS_ALL(){
    static const UnitTestDatabase database = make_BENCHMARKS_ALL();
    return database;
}



BenchmarkRunner_Descriptor::BenchmarkRunner_Descriptor()
    : ComputerProgramDescriptor(
        "BenchmarkRunner",
        "Nintendo Switch",
        "Benchmark Runner",
        "",
        "UI to run benchmarks.",
        PanelQualityStanding::DEVELOPER
    )
{}
class BenchmarkRunner_Descriptor::Stats : public StatsTracker{
public:
    Stats()
        : benchmarks(m_stats["Benchmarks"])
        , passed(m_stats["Passed"])
        , failed(m_stats["Failed"])
        , skipped(m_stats["Skipped"])
        , oom(m_stats["OOM"])
    {
        m_display_order.emplace_back("Benchmarks");
        m_display_order.emplace_back("Passed");
        m_display_order.emplace_back("Failed");
        m_display_order.emplace_back("Skipped");
        m_display_order.emplace_back("OOM");
    }

    std::atomic<uint64_t>& benchmarks;
    std::atomic<uint64_t>& passed;
    std::atomic<uint64_t>& failed;
    std::atomic<uint64_t>& skipped;
    std::atomic<uint64_t>& oom;
};
std::unique_ptr<StatsTracker> BenchmarkRunner_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}



BenchmarkRunner::~BenchmarkRunner(){
    SUBSTRING.remove_listener(*this);
    RUN_MODE.remove_listener(*this);
}
BenchmarkRunner::BenchmarkRunner()
    : RUN_MODE(
        "<b>Run Mode:</b>",
        {
            {RunMode::RUN_ONE,              "run-one",              "Run One Benchmark"},
            {RunMode::RUN_SUBSTRING_MATCH,  "run-substring-match",  "Run Matching Substrings"},
            {RunMode::RUN_ALL,              "run-all",              "Run All Benchmarks"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        RunMode::RUN_SUBSTRING_MATCH
    )
    , SINGLE_BENCHMARK_LABEL("<b>Benchmark Name:</b>")
    , SINGLE_BENCHMARK(
        BENCHMARK_SELECT_DATABASE(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , SUBSTRING_LABEL("<b>Run All Benchmarks Containing This Substring:</b>")
    , SUBSTRING(false, LockMode::LOCK_WHILE_RUNNING, "", "YUVConversion")
    , BENCHMARKS_TO_RUN(
        "<b>Benchmarks to Run:</b>",
        LockMode::READ_ONLY,
        "", ""
    )
    , RESULTS(
        "<b>Results:</b>",
        LockMode::READ_ONLY,
        "", ""
    )
{
    PA_ADD_OPTION(RUN_MODE);
    PA_ADD_STATIC(SINGLE_BENCHMARK_LABEL);
    PA_ADD_OPTION(SINGLE_BENCHMARK);
    PA_ADD_STATIC(SUBSTRING_LABEL);
    PA_ADD_OPTION(SUBSTRING);
    PA_ADD_STATIC(BENCHMARKS_TO_RUN);
    PA_ADD_STATIC(RESULTS);

    update_visibility();
    update_benchmarks_to_run();

    RUN_MODE.add_listener(*this);
    SUBSTRING.add_listener(*this);
}
void BenchmarkRunner::on_config_value_changed(void* object){
    if (object == &SUBSTRING){
        update_benchmarks_to_run();
    }else{
        update_visibility();
    }
}
void BenchmarkRunner::update_visibility(){
    const RunMode run_mode = RUN_MODE;
    const ConfigOptionState single_visibility = run_mode == RunMode::RUN_ONE
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;
    const ConfigOptionState substring_visibility = run_mode == RunMode::RUN_SUBSTRING_MATCH
        ? ConfigOptionState::ENABLED
        : ConfigOptionState::HIDDEN;

    SINGLE_BENCHMARK_LABEL.set_visibility(single_visibility);
    SINGLE_BENCHMARK.set_visibility(single_visibility);
    SUBSTRING_LABEL.set_visibility(substring_visibility);
    SUBSTRING.set_visibility(substring_visibility);
    BENCHMARKS_TO_RUN.set_visibility(substring_visibility);
}
void BenchmarkRunner::update_benchmarks_to_run(){
    std::string benchmark_names;
    const size_t num_matching = BENCHMARKS_ALL().for_each_matching(
        SUBSTRING,
        [&](const std::shared_ptr<const UnitTest>& benchmark){
            benchmark_names += benchmark->name() + "\n";
        }
    );
    BENCHMARKS_TO_RUN.set(benchmark_names);
    BENCHMARKS_TO_RUN.set_label("<b>Benchmarks to Run: " + tostr_u_commas(num_matching) + "</b>");
}


void BenchmarkRunner::program(ProgramEnvironment& env, CancellableScope& scope){
    RESULTS.set("");

    m_env = &env;
    ScopeExit clear_env([this]{
        m_env = nullptr;
    });

    PokemonAutomation::UnitTestRunner runner(
        &scope,
        env.logger(),
        GlobalThreadPools::unlimited_normal(),
        0,
        BENCHMARK_MAX_THREADS
    );
    runner.set_log_name(TestLogName::BENCHMARK);
    runner.add_listener(*this);

    auto add_matching = [&](const std::string& name_substring){
        BENCHMARKS_ALL().for_each_matching(
            name_substring,
            [&](const std::shared_ptr<const UnitTest>& benchmark){
                runner.add_test(benchmark);
            }
        );
    };

    switch ((RunMode)RUN_MODE){
    case RunMode::RUN_ONE:{
        auto iter = BENCHMARKS_ALL().find(SINGLE_BENCHMARK.slug());
        if (iter == BENCHMARKS_ALL().end()){
            throw InternalProgramError(
                &env.logger(),
                PA_CURRENT_FUNCTION,
                "Benchmark does not exist: " + SINGLE_BENCHMARK.display_name()
            );
        }
        runner.add_test(iter->second);
        break;
    }
    case RunMode::RUN_SUBSTRING_MATCH:
        add_matching(SUBSTRING);
        break;
    case RunMode::RUN_ALL:
        add_matching("");
        break;
    }

    runner.run();
}

void BenchmarkRunner::on_test_finished(
    std::shared_ptr<const UnitTest> benchmark,
    UnitTestResult result
){
    if (m_env == nullptr){
        return;
    }
    BenchmarkRunner_Descriptor::Stats& stats = m_env->current_stats<BenchmarkRunner_Descriptor::Stats>();
    stats.benchmarks++;
    switch (result.result){
    case UnitTestResult::PASSED:
        stats.passed++;
        RESULTS.append(benchmark->name() + ": " + result.message + "\n");
        break;
    case UnitTestResult::FAILED:
        stats.failed++;
        RESULTS.append("FAILED: " + benchmark->name() + ": " + result.message + "\n");
        break;
    case UnitTestResult::SKIPPED:
        stats.skipped++;
        RESULTS.append("SKIPPED: " + benchmark->name() + "\n");
        break;
    case UnitTestResult::OOM:
        stats.oom++;
        RESULTS.append("OOM: " + benchmark->name() + "\n");
        break;
    }
    m_env->update_stats();
}


}
}
