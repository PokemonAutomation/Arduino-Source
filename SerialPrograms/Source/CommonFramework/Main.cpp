
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <QString>
#include <QMetaEnum>
#include <QApplication>
#include <QSurfaceFormat>
#include <QTimer>
#include <atomic>
#include "Common/Cpp/Logging/LastLogTracker.h"
#include "Common/Cpp/Logging/FileLogger.h"
#include "Common/Cpp/Logging/GlobalLogger.h"
#include "Common/Cpp/Logging/MultiOutputLogger.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/Filesystem/FileIO.h"
#include "Common/Cpp/Concurrency/Qt6.9ThreadBugWorkaround.h"
#include "Common/Cpp/Concurrency/AsyncTask.h"
#include "Common/Cpp/Concurrency/FireForgetDispatcher.h"
#include "Common/Cpp/Concurrency/Watchdog.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/ImageResolution.h"
#include "Common/Cpp/ScopeExit.h"
#include "Common/Qt/GlobalThreadPoolsQt.h"
#include "StaticRegistration.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/Tools/GlobalThreadPools.h"
#include "CommonFramework/Panels/OptionsPanel.h"
#include "CommonFramework/VideoPipeline/Backends/CameraImplementations.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "Tests/CommandLineTests.h"
#include "ControllerInput/ControllerInput.h"
#ifdef PA_SDL
#include "ControllerInput/Gamepad/GlobalGamepadTracker.h"
#endif
#include "Controllers/SerialPort/SerialPortPollerQt.h"
#include "Integrations/DiscordSettingsOption.h"
#include "Integrations/DiscordSocial/DiscordSocial.h"
#include "Integrations/DppIntegration/DppClient.h"
#include "Integrations/DiscordWebhook.h"
#include "Integrations/McpServer/McpServerHost.h"
#include "VideoPipeline/Backends/MediaServicesQt6.h"
#include "ErrorReports/ProgramDumper.h"
#include "ErrorReports/ErrorReports.h"
#include "Environment/HardwareValidation.h"
//#include "Tools/StatsDatabase.h"
//#include "Windows/DpiScaler.h"
#include "Logging/Logger.h"
#include "Logging/OutputRedirector.h"
#include "Startup/SetupSettings.h"
#include "Startup/NewVersionCheck.h"
#include "Windows/MainWindow.h"
#include "GlobalSettingsPanel.h"
#include "GlobalServices.h"
#include "PersistentSettings.h"
#include "NintendoSwitch/NintendoSwitch_SettingsPanel.h"

using namespace PokemonAutomation;

Q_DECLARE_METATYPE(std::string)

void set_working_directory(){
    const std::string app_dir = Filesystem::application_binary_directory().string_slash_normalized();
    const std::string bundle_dir = "/Contents/MacOS";
    const std::string bundle_suffix = ".app" + bundle_dir;
    if (app_dir.size() > bundle_suffix.size() &&
        app_dir.compare(app_dir.size() - bundle_suffix.size(), bundle_suffix.size(), bundle_suffix) == 0){
        //  a macOS bundle. Change working directory to the folder that hosts the .app folder.
        const std::string app_bundle_path = app_dir.substr(0, app_dir.size() - bundle_dir.size());
        const Filesystem::Path base_folder_path = Filesystem::Path(app_bundle_path).parent_path();
        std::error_code ec;
        Filesystem::set_current_path(base_folder_path, ec);
    }
}

namespace PokemonAutomation{


//  Define the global logger singleton for this GUI application.
FileLogger& global_file_logger(){
    static FileLogger logger(
        GlobalThreadPools::unlimited_normal(),
        FileLoggerConfig{
            .file_path = USER_FILE_PATH() + Filesystem::application_binary_name().stem().string() + ".log",
        }
    );
    return logger;
}

}


struct CommandLineParsedArgs{
    bool command_line_test_mode = false;
    bool augment_test_color_distortions = false;
    std::string test_substring;
    bool test_substring_missing_value = false;
    //  "--benchmark" or "--benchmark-substring <value>": run the benchmarks.
    bool benchmark_mode = false;
    std::string benchmark_substring;
    bool benchmark_substring_missing_value = false;
    std::string log_level_name;
    bool log_level_missing_value = false;
    bool disable_file_logger = false;
    //  "--mcp" or "--mcp-port <port>": start the MCP server for AI agents at launch.
    bool start_mcp_server = false;
    std::string mcp_port_text;
    bool mcp_port_missing_value = false;
};

CommandLineParsedArgs parse_command_line_args(int argc, char *argv[]){
    CommandLineParsedArgs args;
    for (size_t i = 0; i < argc; i++){
        if (strcmp(argv[i], "--command-line-test-mode") == 0){
            args.command_line_test_mode = true;
        }
        else if (strcmp(argv[i], "--augment-color-distortions") == 0){
            args.augment_test_color_distortions = true;
        }
        else if (strcmp(argv[i], "--test-substring") == 0){
            if (i + 1 < argc){
                args.test_substring = argv[++i];
            }else{
                args.test_substring_missing_value = true;
            }
        }
        else if (strcmp(argv[i], "--benchmark") == 0){
            args.benchmark_mode = true;
        }
        else if (strcmp(argv[i], "--benchmark-substring") == 0){
            args.benchmark_mode = true;
            if (i + 1 < argc){
                args.benchmark_substring = argv[++i];
            }else{
                args.benchmark_substring_missing_value = true;
            }
        }
        else if (strcmp(argv[i], "--log-level") == 0){
            if (i + 1 < argc){
                args.log_level_name = argv[++i];
            }else{
                args.log_level_missing_value = true;
            }
        }
        else if (strcmp(argv[i], "--disable-file-logger") == 0){
            args.disable_file_logger = true;
        }
        else if (strcmp(argv[i], "--mcp") == 0){
            args.start_mcp_server = true;
        }
        else if (strcmp(argv[i], "--mcp-port") == 0){
            args.start_mcp_server = true;
            if (i + 1 < argc){
                args.mcp_port_text = argv[++i];
            }else{
                args.mcp_port_missing_value = true;
            }
        }
    }
    return args;
}

//  Given the text of "--mcp-port", return the port, or nothing if the text
//  is not a whole number from 1 to 65535.
std::optional<uint16_t> parse_mcp_port(const std::string& port_text){
    uint32_t port = 0;
    const char* text_end = port_text.data() + port_text.size();
    const std::from_chars_result parsed = std::from_chars(port_text.data(), text_end, port);
    if (parsed.ec != std::errc() || parsed.ptr != text_end || port == 0 || port > UINT16_MAX){
        return std::nullopt;
    }
    return (uint16_t)port;
}



//  Diagnostic, not for merge: a QApplication that logs every GUI-thread event
//  whose delivery takes over 10 ms, with the receiver's class and object name
//  and the event's type number, to find out what stalls the thread.
//  Diagnostic, not for merge: number of QEvent::UpdateRequest events seen.
//  The receiver of an UpdateRequest is always the top-level window that
//  contains the widget update() was called on, so this counts how fast
//  windows are being asked to repaint, without the 10 ms threshold.
static std::atomic<uint64_t> s_update_request_count{0};


class SlowEventApplication : public QApplication{
public:
    using QApplication::QApplication;

    static uint64_t take_update_requests(){
        return s_update_request_count.exchange(0);
    }

    bool notify(QObject* receiver, QEvent* event) override{
        if (event->type() == QEvent::UpdateRequest){
            s_update_request_count.fetch_add(1, std::memory_order_relaxed);
        }
        const auto t0 = std::chrono::steady_clock::now();
        const bool ret = QApplication::notify(receiver, event);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - t0).count();
        if (us > 10000 && receiver != nullptr){
            static const QMetaEnum event_types = QMetaEnum::fromType<QEvent::Type>();
            std::string type_name = event_types.isValid()
                ? QString::fromUtf8(event_types.valueToKey((int)event->type())).toStdString()
                : std::to_string((int)event->type());
            global_logger_tagged().log(
                "Slow GUI event: " + QString::fromUtf8(receiver->metaObject()->className()).toStdString()
                    + " (" + receiver->objectName().toStdString() + ")"
                    + ", type " + type_name
                    + ", " + std::to_string(us / 1000) + "." + std::to_string(us % 1000 / 100) + " ms"
            );
        }
        return ret;
    }
};


int run_program(int argc, char *argv[]){
//    qputenv("QT_RHI_BACKEND", "opengl");

    //  Diagnostic: with PA_NO_VSYNC set, turn vsync off for every window, so the
    //  QRhi backing store presents without waiting for a refresh. QBackingStoreRhiSupport
    //  reads QWindow::requestedFormat().swapInterval() when it creates a window's
    //  swapchain, and a QWidget top-level window's requested format starts as
    //  QSurfaceFormat::defaultFormat(), so this must run before the QApplication
    //  is constructed. If the popped-out video returns to its full frame rate
    //  with PA_NO_VSYNC, the drop is vsync pacing, not work. Not for merge.
    if (qEnvironmentVariableIsSet("PA_NO_VSYNC")){
        QSurfaceFormat format = QSurfaceFormat::defaultFormat();
        format.setSwapInterval(0);
        QSurfaceFormat::setDefaultFormat(format);
    }

#if defined(__APPLE__)
    Filesystem::set_startup_profile(argc, argv);
    SlowEventApplication application(argc, argv);
#else
    SlowEventApplication application(argc, argv);
#endif

    //  Parse command line args:
    const CommandLineParsedArgs args = parse_command_line_args(argc, argv);

#ifdef PA_DPP
    //  Configure OpenSSL before DPP or background tasks create a TLS context.
    std::string dpp_cert_message;
    bool dpp_cert_error = false;
    {
        const std::string cert_env = qgetenv("SSL_CERT_FILE").toStdString();
        const bool use_bundled_cert = cert_env.empty();
        const std::string cert_path = use_bundled_cert
            ? (Filesystem::application_binary_directory() / Filesystem::Path("dpp-cacert.pem")).string_slash_normalized()
            : cert_env;
        FileIO cert_file;
        if (!cert_file.open(Filesystem::Path(cert_path), FileMode::READ | FileMode::BINARY)){
            const std::string error = std::error_code(errno, std::generic_category()).message();
            dpp_cert_error = true;
            dpp_cert_message = "DPP CA certificate bundle cannot be read: " + cert_path +
                " (" + error + "). Discord bot connections may fail.";
        }else{
            if (use_bundled_cert){
                dpp_cert_error = !qputenv("SSL_CERT_FILE", cert_path.c_str());
#ifdef _WIN32
                //  OpenSSL uses the release CRT even when Qt uses the debug CRT.
                //  Set both environment copies so OpenSSL can find the bundle.
                const HMODULE crt = LoadLibraryExW(L"ucrtbase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                ScopeExit unload_crt([crt]{
                    if (crt){
                        FreeLibrary(crt);
                    }
                });
                using PutEnv = int (__cdecl *)(const char*, const char*);
                const PutEnv openssl_putenv = crt
                    ? reinterpret_cast<PutEnv>(GetProcAddress(crt, "_putenv_s"))
                    : nullptr;
                dpp_cert_error = dpp_cert_error ||
                    !openssl_putenv || openssl_putenv("SSL_CERT_FILE", cert_path.c_str()) != 0;
#endif
            }
            dpp_cert_message = dpp_cert_error
                ? "Failed to set SSL_CERT_FILE for DPP: " + cert_path
                : "DPP CA certificate bundle: " + cert_path;
        }
    }
#endif

    {
        const std::string qml_import_path =
            (Filesystem::application_binary_directory() / Filesystem::Path("qml")).string_slash_normalized();
        qputenv("QML_IMPORT_PATH", qml_import_path.c_str());
    }

    GlobalOutputRedirector redirect_stdout(std::cout, "stdout", Color());
    GlobalOutputRedirector redirect_stderr(std::cerr, "stderr", COLOR_RED);

    {
        MultiOutputLogger& logger = global_multi_logger();
        logger.add_listener(global_last_log_history());
        if (!args.disable_file_logger){
            logger.add_listener(global_file_logger());
        }
    }

    Logger& logger = global_logger_tagged();

    logger.log("================================================================================");
    logger.log("Starting Program...");
    logger.log("Current path: " + Filesystem::current_path().string_slash_normalized());
    logger.log("Executable path: " + Filesystem::application_binary_directory().string_slash_normalized());
    logger.log("Program setting folder: " + SETTINGS_PATH());
    logger.log("Program resources folder: " + RESOURCE_PATH());
#ifdef PA_DPP
    logger.log(dpp_cert_message, dpp_cert_error ? COLOR_RED : Color());
#endif

    qRegisterMetaType<size_t>("size_t");
    qRegisterMetaType<uint8_t>("uint8_t");
    qRegisterMetaType<std::string>("std::string");
    qRegisterMetaType<Resolution>("Resolution");

#if defined(__linux) || defined(__APPLE__)
    //  By default Qt uses native menubar but this only works on Windows.
    //  We use menubar in our ButtonDiagram window to choose which controller's button mapping image to show.
    //  So we fix it by don't using native menubar on non-Windows OS.
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeMenuBar);
#endif

    Filesystem::create_directories(Filesystem::Path(SETTINGS_PATH()));
    Filesystem::create_directories(Filesystem::Path(SCREENSHOTS_PATH()));



    ScopeExit cleanup([]{
#ifdef PA_SDL
        global_gamepad_tracker().stop();
#endif
        SerialPortPoller::instance().stop();
        GlobalMediaServices::instance().stop();
    });

    //  Several novice developers struggled to build and run the program due to missing Resources folder.
    //  Add this check to pop a message box when Resources folder is missing.
    if (!check_resource_folder(logger)){
        return 1;
    }

    //  Read program settings from json file: SerialPrograms-Settings.json.
    try{
        PERSISTENT_SETTINGS().read();
    }catch (const FileException& error){
        logger.error(error.message());
    }catch (const ParseException& error){
        logger.error(error.message());
    }

    //  Load the Switch framework settings now, not only when their panel is opened.
    OptionsPanelWrapper<NintendoSwitch::ConsoleSettingsPanel>().make_panel()->load_json_from_global();

    //  Preload a bunch of stuff now so they are ready later.
    SerialPortPoller::instance().ports();
    get_all_cameras();

    //  Force all the Qt thread pools to be constructed now on the main thread.
    GlobalThreadPools::qt_worker_threadpool();
    GlobalThreadPools::qt_event_threadpool();

    //  Handle command line args
    if (args.command_line_test_mode){
        GlobalSettings::instance().COMMAND_LINE_TEST_MODE = true;
    }
    if (args.benchmark_mode){
        GlobalSettings::instance().COMMAND_LINE_BENCHMARK_MODE = true;
    }
   
    if (args.test_substring_missing_value){
        global_logger_command_line().error("--test-substring requires a value");
        return 1;
    }
    if (args.benchmark_substring_missing_value){
        global_logger_command_line().error("--benchmark-substring requires a value");
        return 1;
    }
    if (args.benchmark_mode && args.command_line_test_mode){
        global_logger_command_line().error(
            "--command-line-test-mode can't be combined with --benchmark or --benchmark-substring. "
            "Run the unit tests and the benchmarks separately."
        );
        return 1;
    }
    if (args.log_level_missing_value){
        global_logger_command_line().error("--log-level requires a value, one of: " + all_log_level_names());
        return 1;
    }
    if (!args.log_level_name.empty()){
        //  Which log lines the command-line tests print, e.g. "verbose" to also print every OCR read.
        const std::optional<LogLevel> log_level = parse_log_level(args.log_level_name);
        if (!log_level){
            global_logger_command_line().error(
                "Unknown --log-level \"" + args.log_level_name + "\". Use one of: " + all_log_level_names()
            );
            return 1;
        }
        set_command_line_log_level(*log_level);
    }
    if (args.mcp_port_missing_value){
        global_logger_command_line().error("--mcp-port requires a port number");
        return 1;
    }
    uint16_t mcp_port = Integration::MCP_SERVER_DEFAULT_PORT;
    if (!args.mcp_port_text.empty()){
        const std::optional<uint16_t> parsed_port = parse_mcp_port(args.mcp_port_text);
        if (!parsed_port){
            global_logger_command_line().error(
                "Invalid --mcp-port \"" + args.mcp_port_text + "\". Use a number from 1 to 65535."
            );
            return 1;
        }
        mcp_port = *parsed_port;
    }

    if (GlobalSettings::instance().COMMAND_LINE_BENCHMARK_MODE){
        return run_command_line_benchmarks(args.benchmark_substring);
    }
    if (GlobalSettings::instance().COMMAND_LINE_TEST_MODE){
        return run_command_line_tests(args.augment_test_color_distortions, args.test_substring);
    }

    //  Check whether the hardware is powerful enough to run this program.
    if (!check_hardware()){
        return 1;
    }

    check_new_version(logger);

    set_working_directory();

    //  Run this asynchronously to we don't block startup.
    AsyncTask task = send_all_unsent_reports(logger, true);



    Integration::DiscordIntegrationSettingsOption& discord_settings = GlobalSettings::instance().DISCORD->integration;
    if (discord_settings.run_on_start){
#ifdef PA_DPP
        Integration::DppClient::Client::instance().connect();
#endif
        discord_settings.on_config_value_changed(nullptr);
    }

#ifdef PA_SOCIAL_SDK
    if (GlobalSettings::instance().RICH_PRESENCE){
        Integration::DiscordSocialSDK::DiscordSocial::instance().run();
    }
#endif


#ifdef PA_SDL
    global_gamepad_tracker().start();
#endif

    //  The MCP server lets AI agents control the Switch, and the main window's
    //  checkbox turns it on and off. With "--mcp", it runs from launch; if it
    //  fails to start, the error is in the log and the app runs on without it.
    Integration::set_up_global_mcp_server(mcp_port);
    if (args.start_mcp_server){
        Integration::global_mcp_server().start();
    }

    MainWindow w;
    w.show();
    w.raise(); //  bring the window to front on macOS
    set_permissions(w);

    //  Diagnostic, not for merge: report repaint-request rate every second.
    {
        QTimer update_request_timer;
        update_request_timer.setInterval(1000);
        QObject::connect(&update_request_timer, &QTimer::timeout, []{
            const uint64_t n = SlowEventApplication::take_update_requests();
            global_logger_tagged().log("GUI UpdateRequests/s: " + std::to_string(n));
        });
        update_request_timer.start();
    }

    const int ret = application.exec();

    //  Write program settings back to the json file.
    std::cout << "Saving Settings..." << std::endl;
    PERSISTENT_SETTINGS().write();

    Integration::shut_down_global_mcp_server();

    return ret;
}


int main(int argc, char *argv[]){
#if 0
    //  Retrieve and store program name
    set_program_path(argv[0]);
#endif

#if defined(__linux__)
    //  Qt multimedia, default to gstreamer to prevent flickering
    //  Easier than the alternative which is compiling qt6multimedia with QT_DEFAULT_MEDIA_BACKEND
    //  See: https://doc.qt.io/qt-6.5/qtmultimedia-index.html
    if (qEnvironmentVariableIsEmpty("QT_MEDIA_BACKEND")){
        qputenv("QT_MEDIA_BACKEND", "gstreamer");
    }
#endif

    //  So far, this is only needed on Mac where static initialization is fucked up.
    PokemonAutomation::register_all_statics();

    setup_crash_handler();

    int ret = run_program(argc, argv);


#ifdef PA_SOCIAL_SDK
    Integration::DiscordSocialSDK::DiscordSocial::instance().stop();
#endif

#ifdef PA_DPP
    Integration::DppClient::Client::instance().stop();
#endif

    //  We must clear the OCR cache or it will crash on Linux when the library
    //  unloads before the cache is destructed from static memory.
    OCR::clear_ocr_cache();

    //  Stop the controllers.
    global_input_stop();

    //  Stop misc. services.
    Integration::DiscordWebhook::DiscordWebhookSender::instance().stop();
    SystemSleepController::instance().stop();
    global_periodic_runner().stop();
    global_watchdog().stop();
    global_file_logger().stop();

//
//  Workaround Qt 6.9 thread-adoption bug on Windows.
//      https://github.com/PokemonAutomation/Arduino-Source/issues/570
//      https://bugreports.qt.io/browse/QTBUG-131892
//
//  Joining threads on Qt 6.9+ Windows will hang!
//
//  Command-line test and benchmark modes get the same exit treatment: the
//  tests or benchmarks are done by the time we get here, nothing after this
//  needs the thread pools, and skipping the joins avoids a hang with no
//  diagnostics when a thread is still inside a task that never finishes.
//
#ifdef PA_ENABLE_QT_ADOPTION_WORKAROUND
    std::cout << "Qt6.9 bug workaround: std::quick_exit() to avoid thread join hangs." << std::endl;
    std::quick_exit(ret);
#else
    if (GlobalSettings::instance().COMMAND_LINE_TEST_MODE){
        std::cout << "Command-line test mode: std::quick_exit() to avoid thread join hangs." << std::endl;
        std::quick_exit(ret);
    }
    if (GlobalSettings::instance().COMMAND_LINE_BENCHMARK_MODE){
        std::cout << "Command-line benchmark mode: std::quick_exit() to avoid thread join hangs." << std::endl;
        std::quick_exit(ret);
    }
#endif

    //  Force stop the thread pools.
    //  This is where all the threads in the program are joined.
    PokemonAutomation::GlobalThreadPools::computation_realtime().stop();
    PokemonAutomation::GlobalThreadPools::computation_normal().stop();
    PokemonAutomation::GlobalThreadPools::unlimited_realtime().stop();
    PokemonAutomation::GlobalThreadPools::unlimited_normal().stop();
    PokemonAutomation::global_dispatcher.stop();

    GlobalThreadPools::qt_worker_threadpool().stop();
    GlobalThreadPools::qt_event_threadpool().stop();

    std::cout << "Exiting main()..." << std::endl;

    return ret;
}
