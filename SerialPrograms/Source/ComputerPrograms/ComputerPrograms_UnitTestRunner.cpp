/*  Unit Test Runner
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Concurrency/PeriodicRunner_Tests.h"
#include "Common/Cpp/Containers/MemoryPool_Tests.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/ExpressionEvaluator_Tests.h"
#include "Common/Cpp/HttpServer/HttpServer_Tests.h"
#include "Common/Cpp/ListenerSet.h"
#include "Common/Cpp/CancellableScope.h"
#include "Controllers/PABotBase2/PABotBase2_CommandQueueCancelRace_Tests.h"
#include "Common/Cpp/Mcp/McpServer_Tests.h"
#include "Common/Cpp/MoveOnlyFunction_Tests.h"
#include "Common/Cpp/ScopeExit.h"
#include "Common/Cpp/PrettyPrint.h"
#include "Common/Cpp/Sockets/ServerSocket_Tests.h"
#include "Common/Cpp/Sockets/Sockets_Tests.h"
#include "Common/Cpp/TestRunners/TestImageDistortionManager.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Common/Qt/QtThreadPool_Tests.h"
#include "Kernels/Kernels_Tests.h"
#include "Pokemon/AutoStory/Pokemon_AutoStorySelect_Tests.h"
#include "CommonFramework/AudioPipeline/AudioInfo_Tests.h"
#include "CommonFramework/AudioPipeline/Tools/ChannelMixer.h"
#include "CommonFramework/AudioPipeline/SinkPipeline_Tests.h"
#include "CommonFramework/AudioPipeline/IO/AudioFileLoader_Tests.h"
#include "CommonFramework/AudioPipeline/Spectrum/FFTStreamer.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTools/ImageStats_Tests.h"
#include "CommonFramework/ImageTypes/ImageRGB32_CustomFree_Tests.h"
#include "CommonFramework/VideoPipeline/Backends/VideoFrameBufferCache_Tests.h"
#include "CommonFramework/VideoPipeline/UI/VideoOverlayDrawer_Tests.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "CommonFramework/VideoPipeline/Backends/SDLCameraFormat_Tests.h"
#include "CommonFramework/VideoPipeline/Backends/VideoFrameQt_Tests.h"
#include "CommonFramework/VideoPipeline/Backends/VideoFrameRhiUniforms_Tests.h"
#include "CommonFramework/VideoPipeline/CopiedYUVFrame_Tests.h"
#include "CommonFramework/VideoPipeline/SnapshotManager_Tests.h"
#include "CommonFramework/VideoPipeline/YUVFrameConversion_Tests.h"
#include "CommonTools/VisualDetectors/BlackBorderDetector.h"
#include "CommonTools/OCR/OCR_Tests.h"
#include "Controllers/JoystickTools_Tests.h"
#include "ML/Inference/ML_PaddleOCRPipeline.h"
#include "ML/Models/ML_ModelCache.h"
#if __APPLE__
#include "ML/Models/ML_ONNXModelEditing.h"
#include "ML/Models/ML_ONNXModelParsing.h"
#endif

#include "NintendoSwitch/Inference/NintendoSwitch_CheckOnlineDetector.h"
#include "NintendoSwitch/Inference/NintendoSwitch_FailedToConnectDetector.h"
#include "NintendoSwitch/Inference/NintendoSwitch_UpdatePopupDetector.h"
#include "NintendoSwitch/Programs/Typewriter/NintendoSwitch_Typewriter_Tests.h"
#include "NintendoSwitch/Controllers/SysbotBase/SysbotBase_Connection.h"
#include "PokemonBDSP/PokemonBDSP_Tests.h"

#include "VideoGames/PokemonHome/PokemonHome_Tests.h"
#include "VideoGames/PokemonSwSh/PokemonSwSh_Tests.h"
#include "VideoGames/PokemonLA/PokemonLA_Tests.h"
#include "VideoGames/PokemonSV/PokemonSV_Tests.h"
#include "VideoGames/PokemonLZA/PokemonLZA_Tests.h"
#include "VideoGames/PokemonChampions/PokemonChampions_Tests.h"
#include "VideoGames/PokemonFRLG/PokemonFRLG_Tests.h"
#include "VideoGames/PokemonRSE/PokemonRSE_Tests.h"

#include "ComputerPrograms_BenchmarkRunner.h"
#include "ComputerPrograms_UnitTestRunner.h"

namespace PokemonAutomation{
namespace ComputerPrograms{






UnitTestDatabase make_UNIT_TESTS_ALL(){
    UnitTestDatabase ret;

    add_tests_QtEventThreadPool(ret, GlobalThreadPools::computation_normal());
    add_tests_Sockets(ret, GlobalThreadPools::unlimited_normal());
    add_tests_ServerSocket(ret, GlobalThreadPools::unlimited_normal());
    add_tests_HttpServer(ret, GlobalThreadPools::unlimited_normal());
    add_tests_McpServer(ret, GlobalThreadPools::unlimited_normal());
    add_tests_BlackBorderDetector(ret);
    add_tests_ExpressionEvaluator(ret);
    add_tests_ListenerSet(ret);
    add_tests_CancellableScope(ret, GlobalThreadPools::unlimited_normal());
    PABotBase2::add_tests_CommandQueueCancelRace(ret, GlobalThreadPools::unlimited_normal());
    add_tests_MoveOnlyFunction(ret);
    add_tests_PeriodicRunner(ret);
    add_tests_MemoryPool(ret);
    SysbotBase::add_tests_SysbotBasePing(ret);
    SysbotBase::add_tests_SysbotBaseReceiveLine(ret);
    SysbotBase::add_tests_SysbotBaseShutdown(ret);
    add_tests_AudioInfo(ret);
    add_tests_ChannelMixerMatrix(ret);
    add_tests_FFTStreamer(ret);
    add_tests_SinkPipeline(ret);
    add_tests_AudioFileLoader(ret);
    add_tests_ImageStats(ret);
    add_tests_ImageRGB32_CustomFree(ret);
    add_tests_VideoFrameBufferCache(ret);
    add_tests_VideoOverlayDrawer(ret);
    add_tests_YUVFrameConversion(ret);
    add_tests_VideoFrameQt(ret);
    add_tests_CopiedYUVFrame(ret);
    add_tests_SDLCameraFormat(ret);
    add_tests_VideoFrameRhiUniforms(ret);
    add_tests_SnapshotManager(ret);
    add_tests_JoystickTools(ret);
    ML::add_tests_ModelCache(ret);
#if __APPLE__
    //  Only macOS uses it, to work around CoreML.
    ML::add_tests_ONNXModelParsing(ret);
    ML::add_tests_ONNXModelEditing(ret);
#endif
    ML::add_tests_PaddleOCRPipeline(ret);
    OCR::add_tests(ret);
    Kernels::add_tests(ret);
    Pokemon::add_tests_AutoStorySelect(ret);
    NintendoSwitch::add_tests_CheckOnlineDetector(ret);
    NintendoSwitch::add_tests_FailedToConnectDetector(ret);
    NintendoSwitch::add_tests_UpdatePopupDetector(ret);
    NintendoSwitch::Typewriter::add_tests_TypewriterTextMapping(ret);
    NintendoSwitch::PokemonBDSP::add_tests(ret);
    NintendoSwitch::PokemonFRLG::add_tests(ret);
    NintendoSwitch::PokemonRSE::add_tests(ret);
    NintendoSwitch::PokemonHome::add_tests(ret);
    NintendoSwitch::PokemonSwSh::add_tests(ret);
    NintendoSwitch::PokemonLA::add_tests(ret);
    NintendoSwitch::PokemonSV::add_tests(ret);
    NintendoSwitch::PokemonLZA::add_tests(ret);
    NintendoSwitch::PokemonChampions::add_tests(ret);

    return ret;
}




const UnitTestDatabase& UNIT_TESTS_ALL(){
    static UnitTestDatabase database = make_UNIT_TESTS_ALL();
    return database;
}


StringSelectDatabase make_TEST_DATABASE(){
    StringSelectDatabase database;
    for (auto& test : UNIT_TESTS_ALL()){
        database.add_entry(StringSelectEntry(test.first, test.first));
    }
    return database;
}
const std::shared_ptr<const StringSelectDatabase>& TEST_DATABASE(){
    static const std::shared_ptr<const StringSelectDatabase> database =
        std::make_shared<StringSelectDatabase>(make_TEST_DATABASE());
    return database;
}


namespace{

void enable_and_log_test_image_distortions(Logger& logger){
    enable_test_image_distortions(UNIT_TEST_RESOURCE_PATH());
    const TestImageDistortionManager& manager = *test_image_distortion_manager();
    std::string labels;
    for (size_t c = 0; c < manager.num_test_distortions(); c++){
        labels += c == 0 ? "" : ", ";
        labels += manager.test_distortion_label(c);
    }
    logger.log("Color distortion augmentation enabled. Image tests with labeled images also run with: " + labels);
}

size_t MAX_NUM_TESTS_TO_SHOWN = 1000;

}



UnitTestRunner_Descriptor::UnitTestRunner_Descriptor()
    : ComputerProgramDescriptor(
        "UnitTestRunner",
        "Nintendo Switch",
        "Unit Test Runner",
        "",
        "UI to run unit tests.",
        PanelQualityStanding::DEVELOPER
    )
{}
class UnitTestRunner_Descriptor::Stats : public StatsTracker{
public:
    Stats()
        : tests(m_stats["Tests"])
        , passed(m_stats["Passed"])
        , failed(m_stats["Failed"])
        , skipped(m_stats["Skipped"])
        , oom(m_stats["OOM"])
    {
        m_display_order.emplace_back("Tests");
        m_display_order.emplace_back("Passed");
        m_display_order.emplace_back("Failed");
        m_display_order.emplace_back("Skipped");
        m_display_order.emplace_back("OOM");
    }

    std::atomic<uint64_t>& tests;
    std::atomic<uint64_t>& passed;
    std::atomic<uint64_t>& failed;
    std::atomic<uint64_t>& skipped;
    std::atomic<uint64_t>& oom;
};
std::unique_ptr<StatsTracker> UnitTestRunner_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}





UnitTestRunner::~UnitTestRunner(){
    SUBSTRING_TEST.remove_listener(*this);
    RUN_MODE.remove_listener(*this);
}
UnitTestRunner::UnitTestRunner()
    : RESOURCE_LABEL("<b>Test Resources Path:</b>")
    , RESOURCE_PATH(
        false,
        LockMode::READ_ONLY,
        UNIT_TEST_RESOURCE_PATH(),
        ""
    )
    , RUN_MODE(
        "<b>Run Mode:</b>",
        {
            {RunMode::RUN_ONE,              "run-one",              "Run One Test"},
            {RunMode::RUN_SUBSTRING_MATCH,  "run-substring-match",  "Run Matching Substrings"},
            {RunMode::RUN_ALL,              "run-all",              "Run All Tests"},
        },
        LockMode::LOCK_WHILE_RUNNING,
        RunMode::RUN_SUBSTRING_MATCH
    )
    , SINGLE_TEST_LABEL("<b>Test Name:</b>")
    , SINGLE_TEST(
        TEST_DATABASE(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , SUBSTRING_TEST_LABEL("<b>Run All Tests Containing This Substring:</b>")
    , SUBSTRING_TEST(false, LockMode::LOCK_WHILE_RUNNING, "", "PokemonSwSh")
    , USE_IMAGE_DISTORTION_AUGMENTATIONS(
        "<b>Also Run With Image Distortion Augmentations:</b><br>"
        "Each image test will also be run with additional image distortion augmentations to simulate "
        "different capture card distortions.<br>"
        "Only images with a recorded distortion label are used to augment the tests.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , TESTS_TO_RUN(
        "<b>Tests to Run:</b>",
        LockMode::READ_ONLY,
        "", ""
    )
    , PASSED_TESTS(
        "<b>Passing Tests:</b>",
        LockMode::READ_ONLY,
        "", ""
    )
    , FAILED_TESTS(
        "<b>Failing Tests:</b>",
        LockMode::READ_ONLY,
        "", ""
    )
{
    PA_ADD_STATIC(RESOURCE_LABEL);
    PA_ADD_STATIC(RESOURCE_PATH);
    PA_ADD_OPTION(RUN_MODE);
    PA_ADD_STATIC(SINGLE_TEST_LABEL);
    PA_ADD_OPTION(SINGLE_TEST);
    PA_ADD_STATIC(SUBSTRING_TEST_LABEL);
    PA_ADD_OPTION(SUBSTRING_TEST);
    PA_ADD_OPTION(USE_IMAGE_DISTORTION_AUGMENTATIONS);
    PA_ADD_STATIC(TESTS_TO_RUN);
    PA_ADD_OPTION(PASSED_TESTS);
    PA_ADD_OPTION(FAILED_TESTS);

    UnitTestRunner::on_config_value_changed(this);

    RUN_MODE.add_listener(*this);
    SUBSTRING_TEST.add_listener(*this);
}
void UnitTestRunner::on_config_value_changed(void* object){
    if (object == &RUN_MODE){
        SINGLE_TEST_LABEL.set_visibility(ConfigOptionState::HIDDEN);
        SINGLE_TEST.set_visibility(ConfigOptionState::HIDDEN);
        SUBSTRING_TEST_LABEL.set_visibility(ConfigOptionState::HIDDEN);
        SUBSTRING_TEST.set_visibility(ConfigOptionState::HIDDEN);
        TESTS_TO_RUN.set_visibility(ConfigOptionState::HIDDEN);

        switch ((RunMode)RUN_MODE){
        case RunMode::RUN_ONE:
            SINGLE_TEST_LABEL.set_visibility(ConfigOptionState::ENABLED);
            SINGLE_TEST.set_visibility(ConfigOptionState::ENABLED);
            break;
        case RunMode::RUN_SUBSTRING_MATCH:
            SUBSTRING_TEST_LABEL.set_visibility(ConfigOptionState::ENABLED);
            SUBSTRING_TEST.set_visibility(ConfigOptionState::ENABLED);
            TESTS_TO_RUN.set_visibility(ConfigOptionState::ENABLED);
            break;
        case RunMode::RUN_ALL:
            break;
        }
        return;
    }
    if (object == &SUBSTRING_TEST){
        std::string name = SUBSTRING_TEST;
        TESTS_TO_RUN.set("");
        size_t num_shown = 0;
        size_t count = UNIT_TESTS_ALL().for_each_matching(name, [&](std::shared_ptr<const UnitTest> test){
            if (++num_shown <= MAX_NUM_TESTS_TO_SHOWN){
                TESTS_TO_RUN.append(test->name() + "\n");
            }
        });
        if (count > MAX_NUM_TESTS_TO_SHOWN){
            TESTS_TO_RUN.append("<" + tostr_u_commas(count - MAX_NUM_TESTS_TO_SHOWN) + " more...>\n");
        }
        TESTS_TO_RUN.set_label("<b>Tests to Run: " + tostr_u_commas(count) + "</b>");
    }
}


void UnitTestRunner::program(ProgramEnvironment& env, CancellableScope& scope){
    m_total_failed.store(0, std::memory_order_release);
    PASSED_TESTS.set("");
    FAILED_TESTS.set("");

    m_env = &env;
    ScopeExit run_on_exit([this]{
        m_env = nullptr;
    });

    if (USE_IMAGE_DISTORTION_AUGMENTATIONS){
        try{
            enable_and_log_test_image_distortions(env.logger());
        }catch (Exception& e){
            throw UserSetupError(env.logger(), "Unable to load image distortion data: " + e.to_str());
        }
    }else{
        disable_test_image_distortions();
    }

    //  Uncapped pool: the runner caps the # of concurrently running tests itself, and
    //  dispatch_now_blocking() would stall the dispatcher once a capped pool saturates.
    PokemonAutomation::UnitTestRunner runner(
        &scope,
        env.logger(),
        GlobalThreadPools::unlimited_normal()
    );
    runner.add_listener(*this);


    const UnitTestDatabase& all_tests = UNIT_TESTS_ALL();

    auto add_matching = [&](const std::string& filter){
        all_tests.for_each_matching(filter, [&](std::shared_ptr<const UnitTest> test){
            runner.add_test(test);
        });
    };

    switch ((RunMode)RUN_MODE){
    case RunMode::RUN_ONE:{
        auto iter = all_tests.find(SINGLE_TEST.slug());
        if (iter == all_tests.end()){
            throw InternalProgramError(
                &env.logger(),
                PA_CURRENT_FUNCTION,
                "Test does not exist: " + SINGLE_TEST.display_name()
            );
        }
        runner.add_test(iter->second);
        break;
    }
    case RunMode::RUN_SUBSTRING_MATCH:
        add_matching(SUBSTRING_TEST);
        break;
    case RunMode::RUN_ALL:
        add_matching("");
        break;
    }

    runner.run();

    if (m_total_failed.load(std::memory_order_acquire) > 0 && USE_IMAGE_DISTORTION_AUGMENTATIONS){
        FAILED_TESTS.append("See " + UNIT_TEST_DEBUG_PATH() + " for any augmented images that failed the tests.");
    }
}



void UnitTestRunner::on_test_finished(
    std::shared_ptr<const UnitTest> test,
    UnitTestResult result
){
    if (m_env == nullptr){
        return;
    }
    UnitTestRunner_Descriptor::Stats& stats = m_env->current_stats<UnitTestRunner_Descriptor::Stats>();
    stats.tests++;
    switch (result.result){
    case UnitTestResult::PASSED:{
        uint64_t passed = stats.passed.fetch_add(1) + 1;
        if (passed <= MAX_NUM_TESTS_TO_SHOWN){
            PASSED_TESTS.append(test->name() + "\n");
        }else if (passed == MAX_NUM_TESTS_TO_SHOWN + 1){
            PASSED_TESTS.append("<more not shown...>\n");
        }
        break;
    }
    case UnitTestResult::FAILED:{
        uint64_t failed = m_total_failed.fetch_add(1) + 1;
        stats.failed++;
        if (failed <= MAX_NUM_TESTS_TO_SHOWN){
            FAILED_TESTS.append("FAILED: " +  test->name() + ": " + result.message + "\n");
        }else if (failed == MAX_NUM_TESTS_TO_SHOWN + 1){
            FAILED_TESTS.append("<more not shown...>\n");
        }
        break;
    }
    case UnitTestResult::SKIPPED:
        stats.skipped++;
        break;
    case UnitTestResult::OOM:{
        uint64_t failed = m_total_failed.fetch_add(1) + 1;
        stats.oom++;
        if (failed <= MAX_NUM_TESTS_TO_SHOWN){
            FAILED_TESTS.append("OOM: " + test->name() + "\n");
        }else if (failed == MAX_NUM_TESTS_TO_SHOWN + 1){
            FAILED_TESTS.append("<more not shown...>\n");
        }
        break;
    }
    }
    m_env->update_stats();
}






bool CommandLineUnitTestRunner::run(bool augment_color_distortions, const std::string& test_substring){
    if (augment_color_distortions){
        //  Turn on the distortion runs before any test runs. Each `ImageUnitTest` checks the
        //  global manager when it runs, and only runs with distortions if it is on.
        try{
            enable_and_log_test_image_distortions(m_logger);
        }catch (Exception& e){
            m_logger.log("Unable to load the test image distortions: " + e.to_str(), COLOR_RED);
            return true;
        }
    }
    return run_matching(UNIT_TESTS_ALL(), test_substring, TestLogName::UNIT_TEST, 0);
}
bool CommandLineUnitTestRunner::run_benchmarks(const std::string& benchmark_substring){
    return run_matching(BENCHMARKS_ALL(), benchmark_substring, TestLogName::BENCHMARK, BENCHMARK_MAX_THREADS);
}
bool CommandLineUnitTestRunner::run_matching(
    const UnitTestDatabase& database, const std::string& substring,
    TestLogName log_name, size_t max_threads
){
    const TestLogNameForms& log_name_forms = get_log_name_forms(log_name);

    //  Uncapped pool: the runner caps the # of concurrently running tests itself, and
    //  dispatch_now_blocking() would stall the dispatcher once a capped pool saturates.
    PokemonAutomation::UnitTestRunner runner(
        m_logger,
        GlobalThreadPools::unlimited_normal(),
        0,
        max_threads
    );
    runner.set_log_name(log_name);
    runner.add_listener(*this);
    size_t num_matching = database.for_each_matching(substring, [&](std::shared_ptr<const UnitTest> test){
        runner.add_test(test);
    });
    if (!substring.empty()){
        if (num_matching == 0){
            m_logger.log("No " + log_name_forms.lowercase + " name contains \"" + substring + "\". No " + log_name_forms.lowercase_plural + " will be run.", COLOR_ORANGE);
        }else{
            m_logger.log("Running the " + tostr_u_commas(num_matching) + " " + log_name_forms.lowercase_plural + " whose name contains \"" + substring + "\"");
        }
    }
    runner.run();

    const bool any_failed = m_failed_tests.load(std::memory_order_acquire) > 0;
    //  At Error when anything failed, so `--log-level error` still prints this summary.
    m_logger.log(
        log_name_forms.capitalized_plural + " Finished:"
        "\n    Passed:  " + tostr_u_commas(m_passed_tests.load(std::memory_order_acquire)) +
        "\n    Failed:  " + tostr_u_commas(m_failed_tests.load(std::memory_order_acquire)) +
        "\n    Skipped: " + tostr_u_commas(m_skipped_tests.load(std::memory_order_acquire)),
        any_failed ? LogLevel::Error : LogLevel::Info
    );
    return any_failed;
}
void CommandLineUnitTestRunner::on_test_finished(
    std::shared_ptr<const UnitTest>,
    UnitTestResult result
){
    //  Only count the results here: `PokemonAutomation::UnitTestRunner` already logs each one.
    switch (result.result){
    case UnitTestResult::SKIPPED:
        m_skipped_tests++;
        break;
    case UnitTestResult::PASSED:
        m_passed_tests++;
        break;
    case UnitTestResult::FAILED:
    case UnitTestResult::OOM:
        m_failed_tests++;
        break;
    }
}











}
}
