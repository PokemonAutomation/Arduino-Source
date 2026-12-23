/*  Snapshot Dumper
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Globals.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/Tools/PeriodicSnapshotSaver.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
#include "ControllerInput/Keyboard/GlobalKeyboardHidTracker.h"
#include "GameConsole_SnapshotDumper.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{
namespace GameConsole{


SnapshotDumper_Descriptor::SnapshotDumper_Descriptor()
    : ConsoleProgramDescriptor(
        "GameConsole:SnapshotDumper",
        "Game Console", "Snapshot Dumper",
        "Programs/NintendoSwitch/SnapshotDumper.html",
        "Periodically take screenshots.",
        PanelQualityStanding::DEVELOPER,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::NONE,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}

SnapshotDumper::~SnapshotDumper(){
    SNAPSHOT_MODE.remove_listener(*this);
}

SnapshotDumper::SnapshotDumper()
    : PERIOD_MILLISECONDS(
        "<b>Snapshot Period (milliseconds):</b><br>Take screenshot every this many milliseconds.",
        LockMode::UNLOCK_WHILE_RUNNING,
        1000
    )
    , SNAPSHOT_MODE(
        "<b>Snapshot trigger:</b>",
        {
            {SnapshotMode::KEYPRESS,    "key-press",    "Key Press. Press 'Page Down', while the screen is focused."},
            {SnapshotMode::MOUSE_CLICK, "mouse-click",  "Mouse click on the screen."},
            {SnapshotMode::PERIODIC,    "periodic",     "Periodic: every X milliseconds as defined below."},
        },
        LockMode::LOCK_WHILE_RUNNING,
        SnapshotMode::KEYPRESS
    ) 
    , FORMAT(
        "<b>Image Format:</b>",
        {
            {Format::PNG, "png", ".png"},
            {Format::JPG, "jpg", ".jpg"},
        },
        LockMode::UNLOCK_WHILE_RUNNING,
        Format::JPG
    )
{
    PA_ADD_OPTION(SNAPSHOT_MODE);
    PA_ADD_OPTION(PERIOD_MILLISECONDS);
    PA_ADD_OPTION(FORMAT);
    SNAPSHOT_MODE.add_listener(*this);
}

void SnapshotDumper::on_config_value_changed(void* object){
    PERIOD_MILLISECONDS.set_visibility(SNAPSHOT_MODE == SnapshotMode::PERIODIC ? ConfigOptionState::ENABLED : ConfigOptionState::HIDDEN);
}

class SnapshotClickTrigger : public VideoDisplayHidListener{
public:
    ~SnapshotClickTrigger(){
        detach();
    }
    SnapshotClickTrigger(VideoStream& stream, VideoOverlay& overlay, Format format)
        : m_stream(stream)
        , m_overlay(overlay)
        , m_format(format)
    {
        try{
            overlay.add_hid_listener(*this);
        }catch (...){
            detach();
            throw;
        }
    }
    
    virtual void on_mouse_press(double x, double y) override{
        dump_snapshot(m_stream, "ScreenshotDumper", to_format_string(m_format));
    }
    

private:
    void detach(){
        m_overlay.remove_hid_listener(*this);
    }

private:
    VideoStream& m_stream;
    VideoOverlay& m_overlay;
    Format m_format;

};


SnapshotKeyTrigger::~SnapshotKeyTrigger(){
    detach();
}
SnapshotKeyTrigger::SnapshotKeyTrigger(VideoStream& stream, Format format)
    : m_stream(stream)
    , m_format(format)
{
    global_keyboard_tracker().add_listener(*this);
}

void SnapshotKeyTrigger::detach(){
    global_keyboard_tracker().remove_listener(*this);
}
void SnapshotKeyTrigger::run_controller_input(ControllerInputState& state){
    KeyboardInputState* keyboard_state = dynamic_cast<KeyboardInputState*>(&state);
    if (keyboard_state == nullptr){
        return;
    }
    if (!keyboard_state->keys().contains(KeyboardKey::KEY_PAGE_DOWN)){
        return;
    }
    dump_snapshot(m_stream, "ScreenshotDumper", to_format_string(m_format));
}


void SnapshotDumper::program(ConsoleProgramEnvironment& env, CancellableScope& scope){
    std::string folder_path = USER_FILE_PATH() + "ScreenshotDumper/";
    Filesystem::create_directories(Filesystem::Path(folder_path));

    if (SNAPSHOT_MODE == SnapshotMode::KEYPRESS){
        SnapshotKeyTrigger key_trigger(env.console(), FORMAT);
        scope.wait_until_cancel();
    }else if (SNAPSHOT_MODE == SnapshotMode::MOUSE_CLICK){
        SnapshotClickTrigger click_trigger(env.console(), env.console().overlay(), FORMAT);
        scope.wait_until_cancel();
    }else if (SNAPSHOT_MODE == SnapshotMode::PERIODIC){
        PeriodicSnapshotSaver saver(
            env.console(), env.console().video(), scope, folder_path,
            [this]{
                return PeriodicSnapshotSaver::Settings{
                    std::chrono::milliseconds(PERIOD_MILLISECONDS),
                    to_format_string(FORMAT)
                };
            }
        );
        scope.wait_until_cancel();
    }else{
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Unexpected SNAPSHOT_MODE enum.");
    }
}

std::string to_format_string(Format format){
    switch (format){
    case Format::PNG:
        return ".png";
    case Format::JPG:
        return ".jpg";
    default:
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "to_format_string: Unknown Format enum.");
        break;
    }
}

void dump_snapshot(VideoStream& stream, std::string folder_name, std::string format){
    std::string folder_path = USER_FILE_PATH() + folder_name + "/";
    Filesystem::create_directories(Filesystem::Path(folder_path));
    VideoSnapshot last = stream.video().snapshot();
    std::string filename = folder_path + now_to_filestring() + format;
    last->save(filename);
}


}
}

