/*  BDSP Fossil Revival RNG
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/Tools/ErrorDumper.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "GameConsole/Framework/ConsoleSystemSession.h"
#include "CommonTools/Async/InferenceSession.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/PokemonBDSP_Settings.h"
#include "PokemonBDSP/Inference/BoxSystem/PokemonBDSP_BoxShinyDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "PokemonBDSP/Inference/BoxSystem/PokemonBDSP_BoxDetector.h"
#include "CommonTools/Async/InferenceRoutines.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkScenes.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "PokemonBDSP_AdvanceClock.h"
#include "PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_BlinkSeedFinder.h"
#include "PokemonBDSP_RngScripts.h"
#include "PokemonBDSP_StateReidentifier.h"
#include "PokemonBDSP_StateSolver.h"
#include "PokemonBDSP_FossilRevivalRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  The tick the bedroom recordings measured. Used only if too few blinks have
//  arrived to fit one.
const double FOSSIL_MEASURED_TICK_SECONDS = 1.0197;

//  Blinks to collect before the first re-identification attempt.
const size_t FOSSIL_REIDENTIFY_MIN_BLINKS = 8;

//  Attempts that find no fit at all before the blinks are dropped, in case one
//  of them was misread.
const size_t FOSSIL_FAILURES_BEFORE_TRIM = 3;

const Seconds FOSSIL_REIDENTIFY_TIMEOUT = std::chrono::seconds(1200);

//  Extra time left before the press so a re-anchor and the dialogue both fit.
const double FOSSIL_SAFETY_SECONDS = 0.5;

//  How long the joystick is tapped to turn on the spot, and how long the turn
//  animation is given before the dialogue starts.
const Milliseconds FOSSIL_TURN_TAP = 60ms;
const Milliseconds FOSSIL_TURN_SETTLE = 400ms;

//  Double Home: 50 + 100 + 50 + 1000 ms.
const Milliseconds FOSSIL_UNZOOM_TOTAL = 1200ms;
const Milliseconds FOSSIL_PRESS_HOLD = 80ms;

//  How far either side of the target the log lists, to help adjust the delay.
const uint64_t FOSSIL_NEIGHBOURS = 12;

const size_t FOSSIL_NATURE_COUNT = 25;
const size_t FOSSIL_NATURE_NONE = 25;


static IntegerEnumDropdownDatabase make_fossil_nature_database(const std::string& none_label){
    IntegerEnumDropdownDatabase database;
    database.add(FOSSIL_NATURE_NONE, "none", none_label);
    for (size_t c = 0; c < FOSSIL_NATURE_COUNT; c++){
        std::string name = bdsp_nature_name((uint8_t)c);
        std::string slug = name;
        for (char& ch : slug){
            ch = (char)std::tolower((unsigned char)ch);
        }
        database.add(c, slug, name);
    }
    return database;
}


//  BDSP fossil revivals at the Oreburgh Mining Museum. All of them are gifts
//  with 3 guaranteed perfect IVs, either regular ability, no shiny lock, and
//  seven males to every female.
struct FossilPreset{
    const char* slug;
    const char* display;
};
static const FossilPreset FOSSIL_PRESETS[] = {
    {"omanyte",    "Omanyte (Helix Fossil)"},
    {"kabuto",     "Kabuto (Dome Fossil)"},
    {"aerodactyl", "Aerodactyl (Old Amber)"},
    {"lileep",     "Lileep (Root Fossil)"},
    {"anorith",    "Anorith (Claw Fossil)"},
    {"cranidos",   "Cranidos (Skull Fossil)"},
    {"shieldon",   "Shieldon (Armor Fossil)"},
};
const uint8_t FOSSIL_GENDER_RATIO = 31;

static IntegerEnumDropdownDatabase make_fossil_database(){
    IntegerEnumDropdownDatabase database;
    size_t c = 0;
    for (const FossilPreset& preset : FOSSIL_PRESETS){
        database.add(c++, preset.slug, preset.display);
    }
    return database;
}


static const EnumDropdownDatabase<FossilRevivalRng::EyeSource>& fossil_eye_source_database(){
    static const EnumDropdownDatabase<FossilRevivalRng::EyeSource> database({
        {FossilRevivalRng::EyeSource::CAPTURE, "capture",
            "Capture it from the screen (works anywhere, e.g. the museum)"},
        {FossilRevivalRng::EyeSource::BEDROOM, "bedroom",
            "Stock bedroom image for the Player Model above"},
    });
    return database;
}

static const EnumDropdownDatabase<FossilRevivalRng::KeepAwake>& fossil_keep_awake_database(){
    static const EnumDropdownDatabase<FossilRevivalRng::KeepAwake> database({
        {FossilRevivalRng::KeepAwake::OFF, "off", "Nothing"},
        {FossilRevivalRng::KeepAwake::ZL, "zl", "Tap ZL"},
        {FossilRevivalRng::KeepAwake::ZR, "zr", "Tap ZR"},
        {FossilRevivalRng::KeepAwake::RIGHT_STICK, "right-stick", "Flick the right stick"},
    });
    return database;
}

static const EnumDropdownDatabase<FossilRevivalRng::AntiFidget>& fossil_anti_fidget_database(){
    static const EnumDropdownDatabase<FossilRevivalRng::AntiFidget> database({
        {FossilRevivalRng::AntiFidget::CAMERA, "camera", "Flick the camera stick"},
        {FossilRevivalRng::AntiFidget::PLUS_LEFT, "plus-left", "Press + then Left (Underground tool)"},
        {FossilRevivalRng::AntiFidget::OFF, "off", "Nothing"},
    });
    return database;
}

static const EnumDropdownDatabase<FossilRevivalRng::ShinyWanted>& fossil_shiny_database(){
    static const EnumDropdownDatabase<FossilRevivalRng::ShinyWanted> database({
        {FossilRevivalRng::ShinyWanted::ANY,    "any",    "Any"},
        {FossilRevivalRng::ShinyWanted::SHINY,  "shiny",  "Shiny (star or square)"},
        {FossilRevivalRng::ShinyWanted::SQUARE, "square", "Square shiny only"},
    });
    return database;
}

static const EnumDropdownDatabase<FossilRevivalRng::GenderWanted>& fossil_gender_database(){
    static const EnumDropdownDatabase<FossilRevivalRng::GenderWanted> database({
        {FossilRevivalRng::GenderWanted::ANY,    "any",    "Any"},
        {FossilRevivalRng::GenderWanted::MALE,   "male",   "Male"},
        {FossilRevivalRng::GenderWanted::FEMALE, "female", "Female"},
    });
    return database;
}

static const EnumDropdownDatabase<FossilRevivalRng::AbilityWanted>& fossil_ability_database(){
    static const EnumDropdownDatabase<FossilRevivalRng::AbilityWanted> database({
        {FossilRevivalRng::AbilityWanted::ANY,    "any",    "Any"},
        {FossilRevivalRng::AbilityWanted::FIRST,  "first",  "Ability 1"},
        {FossilRevivalRng::AbilityWanted::SECOND, "second", "Ability 2"},
    });
    return database;
}



FossilRevivalRng_Descriptor::FossilRevivalRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:FossilRevivalRng",
        STRING_POKEMON + " BDSP", "Fossil Revival RNG",
        "",
        "Start right after flying to Oreburgh City: standing where the flight lands, saved "
        "there, with the fossils in the bag. For every fossil it walks to the museum scientist, "
        "hands it over, finds the RNG from an NPC's blinks and presses A on a shiny advance, "
        "then checks it, flies back and saves, or closes the game and tries again.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}



FossilRevivalRng::FossilRevivalRng(GameConsole::ConsoleSystemSession& system)
    : m_system(system)
    , m_section_loop("<font size=4><b>Revival:</b></font>")
    , SCRIPT_WALK_IN(
        false,
        std::string("<b>Walk In:</b><br>Run first, every attempt. Fly to Oreburgh City, save where you land "
        "with the fossils in the bag, and start the program there. This walks from that spot "
        "to standing in front of the scientist, facing him. ") + RNG_SCRIPT_HELP,
        LockMode::LOCK_WHILE_RUNNING,
        "L1400 U1550 R1800 U5600 R300 U100", "L1400 U1550 R1800 U5600 R300 U100"
    )
    , SCRIPT_HAND_OVER(
        false,
        "<b>Hand Over: Up to Yes/No:</b><br>Talk to him up to the \"You have a Fossil for me, "
        "yes?\" Yes/No box. If no Yes/No arrow shows after this, all fossils are done and the "
        "program stops.",
        LockMode::LOCK_WHILE_RUNNING,
        "A A A", "A A A"
    )
    , SCRIPT_HAND_OVER_REST(
        false,
        "<b>Hand Over: The Rest:</b><br>Yes, the top fossil in the list, \"I am in the process "
        "of extracting...\", \"You go outside...\", until you can walk.",
        LockMode::LOCK_WHILE_RUNNING,
        "A A A A", "A A A A"
    )
    , SCRIPT_OUT_AND_BACK(
        false,
        std::string("<b>Go Out and Back In:</b><br>After handing it over: out of the museum and "
        "back in, ending in front of the scientist and facing him. The fossil is only ready "
        "after leaving and coming back. ") + RNG_SCRIPT_HELP,
        LockMode::LOCK_WHILE_RUNNING,
        "D100 L300 D5200 U5600 R300 U100", "D100 L300 D5200 U5600 R300 U100"
    )    , SEED_HERE(
        "<b>Find the Seed Here:</b><br>Find the seed from the NPC's eye in front of the scientist, "
        "the Project_Xs way with 6 advances a tick (about 40 blinks). After a shiny the seed is "
        "kept and only the advance is re-found. Off: use Seed 0 and Seed 1 below for the first "
        "attempt (a miss then stops, since a restart gives a new seed).",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )    , ZOOM_AND_STOP_FIDGET(
        "<b>Stop Fidgeting and Zoom:</b><br>Before the seed: + then Left (stops the player's "
        "fidget) and Home twice (zoom). After the seed: Home twice and A twice to close that "
        "box again. Home twice again after the dialogue to zoom back in for the re-find, and "
        "once more after the final A.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , ALIGN(
        "<b>Line Up With the Target:</b><br>Only 1 advance in 6 can be pressed on. After the "
        "seed, find the nearest wanted advance, work out (target - current) mod 6 and close "
        "and reopen the + box that many times (each close adds one advance), then re-find "
        "and check again, as in Papa Jefe's guide. Off: just aim at the nearest advance that "
        "already lines up.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , SCRIPT_SHIFT(
        false,
        std::string("<b>Shift by One Advance:</b><br>Closes the + box and opens it again, "
        "with the zoom off. ") + RNG_SCRIPT_HELP,
        LockMode::LOCK_WHILE_RUNNING,
        "A A WAIT:500 PLUS WAIT:600 LEFT WAIT:1000", "A A WAIT:500 PLUS WAIT:600 LEFT WAIT:1000"
    )
    , CLOSE_ADVANCES(
        "<b>Advances Added by the Last Box Close:</b><br>Closing the + box before talking "
        "adds this many advances (Project_Xs's \"+1 on menu close\"). Taken into account when "
        "lining up.",
        LockMode::LOCK_WHILE_RUNNING,
        1, 0, 5
    )
    , SCRIPT_TO_RECEIVED(
        false,
        std::string("<b>Talk to the \"You received\" Box:</b><br>The presses from standing in "
        "front of the scientist to the \"You received [fossil]!\" text box, and not one more: "
        "the A on that box revives the fossil, and the program presses it on the target "
        "advance. Check the count by hand once. ") + RNG_SCRIPT_HELP,
        LockMode::LOCK_WHILE_RUNNING,
        "A A A A", "A A A A"
    )
    , FULL_LOOP(
        "<b>Do Every Fossil:</b><br>After the final A: finish the dialogue and check the new "
        "Pokemon (in the party, or in the box once the party is full). Shiny: leave the museum, "
        "fly back to Oreburgh, save, and go on to the next fossil with the same seed. Not shiny "
        "(or nothing close enough): close the game, restart from the save and try again. Stops "
        "when no fossils are left. Off: stop after the final A.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )    , SCRIPT_AFTER_REVIVAL(
        false,
        "<b>After the Final A:</b><br>The presses that finish the dialogue after the revival "
        "(nickname: No, Pokedex entry...) and leave you free to move. Same steps as above.",
        LockMode::LOCK_WHILE_RUNNING,
        "B B B B B B B B", "B B B B B B B B"
    )
    , PARTY_SLOT(
        "<b>First Free Party Slot:</b><br>Where the next revived Pokemon lands. Each shiny "
        "kept fills the next slot, and this is moved on after every save so the next run "
        "starts in the right place. Once the party is full they go to the current box: 7 is "
        "its first slot, 8 the second and so on up to 36. The box must already show the stats panel.",
        LockMode::LOCK_WHILE_RUNNING,
        2, 2, 36
    )
    , SCRIPT_EXIT(
        false,
        "<b>Leave the Museum:</b><br>After a shiny, from in front of the scientist to outside.",
        LockMode::LOCK_WHILE_RUNNING,
        "D100 L300 D5200", "D100 L300 D5200"
    )
    , SCRIPT_FLY_BACK(
        false,
        "<b>Fly Back to Oreburgh:</b><br>After leaving: fly to Oreburgh City, so the save is "
        "made at the fly point where every attempt starts.",
        LockMode::LOCK_WHILE_RUNNING,
        "X W1500 + W2500 D6000 R6000 22L 6U A W1000 A W6000",
        "X W1500 + W2500 D6000 R6000 22L 6U A W1000 A W6000"
    )
    , MAX_ATTEMPTS(
        "<b>Most Attempts Per Fossil:</b><br>Stop after this many restarts without a shiny.",
        LockMode::LOCK_WHILE_RUNNING,
        50, 1, 10000
    )
    , m_section_watch("<font size=4><b>Blink watching:</b></font>")
    , BUILT_IN_EYE(
        "<b>Watch the Museum Girl's Eye:</b><br>Standing in front of the scientist, zoomed in "
        "(Home twice), the girl with purple hair and the orange cap on his left faces the "
        "camera and is always in the same place, so her eye box is built in: X 661, Y 258, "
        "44x55. Check the red box sits on her left eye (on screen). Off: use the Eye Box below.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , EYE_X(
        "<b>Scientist: NPC Eye Box X (px):</b><br>Left edge of the box around the eye that "
        "is watched at the scientist: a museum NPC's that faces the camera. In pixels of a "
        "1920x1080 picture (on a 1280x720 capture, multiply by 1.5). Shows in red on the video.",
        LockMode::LOCK_WHILE_RUNNING,
        904, 0, 1919
    )
    , EYE_Y(
        "<b>Scientist: NPC Eye Box Y (px):</b><br>Top edge of the box, in 1920x1080 pixels.",
        LockMode::LOCK_WHILE_RUNNING,
        486, 0, 1079
    )
    , EYE_WIDTH(
        "<b>Scientist: NPC Eye Box Width (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        41, 4, 400
    )
    , EYE_HEIGHT(
        "<b>Scientist: NPC Eye Box Height (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        53, 4, 400
    )
    , EYE_SOURCE(
        "<b>Eye Image:</b><br>What the watched open eye looks like. Capture it from the "
        "screen (needed for an NPC). The stock image is the player's eye in the bedroom only.",
        fossil_eye_source_database(),
        LockMode::LOCK_WHILE_RUNNING,
        EyeSource::CAPTURE
    )
    , ADVANCES_PER_TICK(
        "<b>Advances Per Tick at the Scientist:</b><br>How many advances pass each tick "
        "(about a second) there: the player plus every person on screen who blinks. 6 in "
        "front of the museum's scientist. The watched eye takes one of them each tick.",
        LockMode::LOCK_WHILE_RUNNING,
        6, 1, 20
    )
    , SEED0(
        false,
        "<b>Seed 0 (with Find the Seed Here off):</b><br>The first PokeFinder seed, in hex.",
        LockMode::LOCK_WHILE_RUNNING,
        "", "0123456789abcdef"
    )
    , SEED1(
        false,
        "<b>Seed 1 (with Find the Seed Here off):</b><br>The second PokeFinder seed, in hex.",
        LockMode::LOCK_WHILE_RUNNING,
        "", "0123456789abcdef"
    )
    , SEARCH_MAX(
        "<b>Search Up To (with Find the Seed Here off):</b><br>The most advances that could have "
        "passed since the seeds were found. In the museum they pass 6 times as fast, so "
        "10 minutes there is about 3,600. Over 100,000 is fine; a wider range only needs a few more blinks.",
        LockMode::LOCK_WHILE_RUNNING,
         1000000, 100, 100000000
    )
    , m_section_pokemon("<font size=4><b>Fossil:</b></font>")
    , FOSSIL(
        "<b>Fossil:</b><br>Which one you are reviving. They all generate the same way "
        "(no perfect IVs, either regular ability, 7 males to 1 female), so this only "
        "names it in the log.",
        make_fossil_database(),
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , TID("<b>TID:</b>", LockMode::LOCK_WHILE_RUNNING, 0)
    , SID("<b>SID:</b>", LockMode::LOCK_WHILE_RUNNING, 0)

    , m_section_filter("<font size=4><b>What you want:</b></font>")
    , SHINY_WANTED(
        "<b>Shiny:</b>",
        fossil_shiny_database(),
        LockMode::LOCK_WHILE_RUNNING,
        ShinyWanted::SHINY
    )
    , MIN_IV(
        "<b>Minimum IV:</b><br>Every stat must be at least this.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 31
    )
    , NATURE_WANTED(
        "<b>Nature:</b>",
        make_fossil_nature_database("Any"),
        LockMode::LOCK_WHILE_RUNNING,
        FOSSIL_NATURE_NONE
    )
    , GENDER_WANTED(
        "<b>Gender:</b>",
        fossil_gender_database(),
        LockMode::LOCK_WHILE_RUNNING,
        GenderWanted::ANY
    )
    , ABILITY_WANTED(
        "<b>Ability:</b>",
        fossil_ability_database(),
        LockMode::LOCK_WHILE_RUNNING,
        AbilityWanted::ANY
    )
    , MAX_WAIT_MINUTES(
        "<b>Longest Wait (minutes):</b><br>Only targets this close are considered. About "
        "one advance a second can be aimed at, and a shiny is 1 in 4,096, so an hour finds "
        "one about 60% of the time. Targets over 100,000 advances away are fine. With the full run, nothing close enough closes the game.",
        LockMode::LOCK_WHILE_RUNNING,
        60, 1, 10080
    )
    , m_section_timing("<font size=4><b>Other:</b></font>")
    , REVIVAL_DELAY(
        "<b>Revival Delay (advances):</b><br>Advances between the final A and the fossil "
        "being generated: 12 (two ticks), measured from three test revivals. If you land later "
        "than the target, raise it by the difference; if earlier, lower it. The log lists "
        "the advances around the target to compare with.",
        LockMode::LOCK_WHILE_RUNNING,
        12, -100000, 100000
    )
    , DIALOGUE_GAP_MS(
        "<b>Time After Each Dialogue Press (ms):</b><br>For the hand-over, the \"You received\" "
        "box, the shift and after the revival. Long enough for each box to finish appearing.",
        LockMode::LOCK_WHILE_RUNNING,
        1200, 100, 10000
    )
    , ROUTE_GAP_MS(
        "<b>Time After Each Walking Press (ms):</b><br>For Walk In, Go Out and Back In, Leave "
        "the Museum and Fly Back. The routes were timed with 400.",
        LockMode::LOCK_WHILE_RUNNING,
        400, 0, 10000
    )
    , PRESS_LATENCY_MS(
        "<b>Press Latency (ms):</b><br>How far ahead to send the final A so it lands on "
        "time. Raise it if you keep landing late.",
        LockMode::LOCK_WHILE_RUNNING,
        50, 0, 1000
    )
    , DRY_RUN(
        "<b>Dry Run:</b><br>Find the target and count down to it, but do not press the "
        "final A (the presses before it still happen).",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , SLEEP_WHEN_DONE(
        "<b>Put the Switch to Sleep When Done:</b><br>When the program finishes or stops "
        "with an error (not when you press Stop), hold Home to open the quick settings and "
        "pick Sleep Mode.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , ANTI_FIDGET(
        "<b>Stop Fidgeting:</b><br>What the program presses now and then so the player "
        "does not start an idle animation while blinks are watched.",
        fossil_anti_fidget_database(),
        LockMode::LOCK_WHILE_RUNNING,
        AntiFidget::OFF
    )
    , FIDGET_EVERY_SECONDS(
        "<b>Stop Fidgeting Every (s):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        60, 10, 600
    )
    , FIDGET_GAP_MS(
        "<b>Wait After + (ms):</b><br>Time between + and Left.",
        LockMode::LOCK_WHILE_RUNNING,
        600, 100, 3000
    )
    , KEEP_AWAKE(
        "<b>Keep Switch Awake:</b><br>Tap a button the game ignores now and then so the "
        "Switch does not sleep or dim during long waits. Only used while Stop Fidgeting "
        "is Nothing. Check once with Dry Run that it changes nothing on screen.",
        fossil_keep_awake_database(),
        LockMode::LOCK_WHILE_RUNNING,
        KeepAwake::ZL
    )
    , KEEP_AWAKE_MINUTES(
        "<b>Keep Awake Every (minutes):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        4, 1, 60
    )
    , TARGET_DISPLAY()
{
    //  Only what is likely to change is shown. Everything else (the routes,
    //  the eye box, the timing) uses its built-in value; the options still
    //  exist so any of them can be shown again when needed.
    PA_ADD_STATIC(m_section_pokemon);
    PA_ADD_OPTION(TID);
    PA_ADD_OPTION(SID);
    PA_ADD_OPTION(PARTY_SLOT);

    PA_ADD_STATIC(m_section_filter);
    PA_ADD_OPTION(SHINY_WANTED);
    PA_ADD_OPTION(MIN_IV);
    PA_ADD_OPTION(NATURE_WANTED);
    PA_ADD_OPTION(GENDER_WANTED);
    PA_ADD_OPTION(ABILITY_WANTED);
    PA_ADD_OPTION(MAX_WAIT_MINUTES);

    PA_ADD_STATIC(m_section_timing);
    PA_ADD_OPTION(DRY_RUN);
    PA_ADD_OPTION(SLEEP_WHEN_DONE);

    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);

    EYE_X.add_listener(*this);
    EYE_Y.add_listener(*this);
    EYE_WIDTH.add_listener(*this);
    EYE_HEIGHT.add_listener(*this);
    BUILT_IN_EYE.add_listener(*this);
    update_eye_preview();
}
FossilRevivalRng::~FossilRevivalRng(){
    BUILT_IN_EYE.remove_listener(*this);
    EYE_HEIGHT.remove_listener(*this);
    EYE_WIDTH.remove_listener(*this);
    EYE_Y.remove_listener(*this);
    EYE_X.remove_listener(*this);
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
}
ImageFloatBox FossilRevivalRng::eye_box() const{
    if (BUILT_IN_EYE){
        //  Measured from the author's zoomed screenshot in front of the scientist.
        return ImageFloatBox(421.0 / 1920.0, 267.0 / 1080.0, 44.0 / 1920.0, 55.0 / 1080.0);
    }
    return ImageFloatBox(
        (double)(uint16_t)EYE_X / 1920.0, (double)(uint16_t)EYE_Y / 1080.0,
        (double)(uint16_t)EYE_WIDTH / 1920.0, (double)(uint16_t)EYE_HEIGHT / 1080.0
    );
}
void FossilRevivalRng::update_eye_preview(){
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
    m_eye_preview = std::make_unique<OverlayBoxScope>(m_system.overlay(), COLOR_RED, eye_box(), "NPC Eye Box");
}
void FossilRevivalRng::on_config_value_changed(void*){
    update_eye_preview();
}



static uint64_t fossil_parse_seed(Logger& logger, const std::string& label, std::string text){
    text.erase(std::remove_if(text.begin(), text.end(), [](char ch){
        return ch == ' ' || ch == '\t';
    }), text.end());
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')){
        text = text.substr(2);
    }
    if (text.empty() || text.size() > 16
        || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos
    ){
        throw UserSetupError(logger, label + " must be up to 16 hex digits. Got: \"" + text + "\"");
    }
    return std::stoull(text, nullptr, 16);
}


//  Everything between leaving the blinks and the final A.
struct FossilApproach{
    bool unzoom = false;
    ShortcutDirection direction = ShortcutDirection::NONE;
    Script dialogue;

    double seconds() const{
        double ret = 0;
        if (unzoom){
            ret += std::chrono::duration<double>(FOSSIL_UNZOOM_TOTAL).count();
        }
        if (direction != ShortcutDirection::NONE){
            ret += std::chrono::duration<double>(FOSSIL_TURN_TAP + FOSSIL_TURN_SETTLE).count();
        }
        return ret + dialogue.seconds() + 0.3;  //  slack, so the final A is never queued behind
    }
};

static void fossil_turn(ProControllerContext& context, ShortcutDirection direction){
    switch (direction){
    case ShortcutDirection::UP:
        pbf_move_left_joystick(context, {0, +1}, FOSSIL_TURN_TAP, FOSSIL_TURN_SETTLE);
        break;
    case ShortcutDirection::DOWN:
        pbf_move_left_joystick(context, {0, -1}, FOSSIL_TURN_TAP, FOSSIL_TURN_SETTLE);
        break;
    case ShortcutDirection::LEFT:
        pbf_move_left_joystick(context, {-1, 0}, FOSSIL_TURN_TAP, FOSSIL_TURN_SETTLE);
        break;
    case ShortcutDirection::RIGHT:
        pbf_move_left_joystick(context, {+1, 0}, FOSSIL_TURN_TAP, FOSSIL_TURN_SETTLE);
        break;
    default:
        break;
    }
}

static void run_approach(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const FossilApproach& approach
){
    if (approach.unzoom){
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 1000ms);
    }
    fossil_turn(context, approach.direction);
    run_script(env, context, "Dialogue before the final A", approach.dialogue);
}


//  Watch an eye until it pins down a single position after a known state, with
//  "npcs" advances to every tick.
static BlinkRecovery fossil_reidentify(
    SingleSwitchProgramEnvironment& env,
    ProControllerContext& context,
    std::vector<std::unique_ptr<EyeBlinkWatcher>>& watchers,
    std::vector<PeriodicInferenceCallback>& callbacks,
    BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config,
    const Xorshift128State& base_state,
    uint64_t search_min, uint64_t search_max,
    uint8_t npcs
){
    BlinkRecovery ret;

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, callbacks);

    WallClock deadline = current_time() + FOSSIL_REIDENTIFY_TIMEOUT;
    WallClock next_nudge = current_time() + config.keep_awake_interval;

    double estimated_threshold = -1;
    size_t estimated_from = 0;
    size_t last_count = 0;
    size_t failures = 0;

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = "the advance was not re-found in "
                + std::to_string(FOSSIL_REIDENTIFY_TIMEOUT.count() / 60) + " minutes";
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);
        keep_awake_if_due(context, next_nudge, config.keep_awake_interval, config.nudge);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watchers, matches, origin)){
            continue;
        }

        if (estimated_threshold <= 0 || matches[0].size() >= estimated_from + estimated_from / 4){
            estimated_threshold = auto_blink_threshold(matches[0]);
            estimated_from = matches[0].size();
        }
        if (!(estimated_threshold > 0)){
            display.set_note("Determining blink threshold...");
            continue;
        }

        std::vector<std::vector<BlinkEvent>> streams =
            build_blink_streams(matches, {estimated_threshold}, origin);
        const std::vector<BlinkEvent>& stream = streams[0];
        display.set_progress(stream.size(), FOSSIL_REIDENTIFY_MIN_BLINKS);

        if (stream.size() == last_count || stream.size() < FOSSIL_REIDENTIFY_MIN_BLINKS){
            continue;
        }
        last_count = stream.size();

        TickFit fit = fit_tick_period(stream);
        double period = fit.period_seconds > 0 ? fit.period_seconds : FOSSIL_MEASURED_TICK_SECONDS;

        std::vector<uint32_t> intervals;
        bool bad_gap = false;
        for (size_t c = 1; c < stream.size(); c++){
            long long ticks = std::llround((stream[c].seconds - stream[c - 1].seconds) / period);
            if (ticks < 1){
                bad_gap = true;
                break;
            }
            intervals.emplace_back((uint32_t)ticks);
        }
        if (bad_gap){
            env.log("Two blinks landed on one tick, so the grouping is off. Waiting for more.",
                COLOR_ORANGE);
            continue;
        }

        ReidentifyRequest request;
        request.base_state = base_state;
        request.search_min = search_min;
        request.search_max = search_max;
        request.npcs = npcs;
        request.method = ReidentifyMethod::Intervals;
        request.intervals = intervals;

        ReidentifyResult result = reidentify_advances(request, &env.logger());
        if (result.ambiguous){
            env.log(std::to_string(stream.size()) + " blinks fit "
                + std::to_string(result.match_count) + " positions. Collecting more.");
            continue;
        }
        if (!result.success){
            failures++;
            env.log(std::to_string(stream.size()) + " blinks: " + result.failure_reason,
                COLOR_ORANGE);
            if (failures >= FOSSIL_FAILURES_BEFORE_TRIM){
                env.log("Dropping the blinks so far in case one was misread.", COLOR_ORANGE);
                watchers[0]->discard_before(current_time());
                failures = 0;
                last_count = 0;
            }
            continue;
        }

        ret.state = base_state;
        ret.clock.anchor_advance = result.advances_to_last_blink;
        ret.clock.anchor_time = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(stream.back().seconds)
        );
        ret.clock.tick_seconds = period;
        ret.clock.npcs = npcs;
        ret.events = stream.size();
        ret.thresholds = {estimated_threshold};
        ret.slots = {0};
        ret.anchor_stream = 0;
        ret.success = true;
        return ret;
    }
}


//  The watchers for one eye box.
struct EyeWatch{
    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;
};

static void make_eye_watch(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    EyeWatch& watch, const ImageFloatBox& box, uint8_t player_model, bool capture,
    const std::string& label
){
    std::vector<BdspEyeTemplate> setups = bedroom_eye_templates(player_model);
    setups[0].box = box;
    setups[0].label = label;
    std::vector<ImageRGB32> eyes;
    if (capture){
        env.log("Capturing the " + label + " eye from the screen. Keep still.");
        eyes.emplace_back(capture_open_eye(env, context, box));
    }else{
        eyes = load_eye_templates(setups);
    }
    watch.watchers.clear();
    watch.callbacks.clear();
    make_blink_watchers(setups, eyes, watch.watchers, watch.callbacks);
}


static void fossil_sleep(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Putting the Switch to sleep.", COLOR_BLUE);
    pbf_press_button(context, BUTTON_HOME, 1500ms, 1500ms);   //  hold: quick settings, Sleep Mode first
    pbf_press_button(context, BUTTON_A, 80ms, 1000ms);
    context.wait_for_all_requests();
}

//  The press can only land between two ticks, and each tick moves every
//  character on screen at once, so only one advance in "npcs" can be aimed at:
//  those on the watched eye's own slot, the one the clock is anchored to.
static bool on_watched_slot(uint64_t advance, uint64_t anchor, uint8_t npcs){
    int64_t diff = (int64_t)advance - (int64_t)anchor;
    int64_t n = (int64_t)npcs;
    return ((diff % n) + n) % n == 0;
}


//  Overworld to the box, whichever tile the X menu cursor was left on.
static void open_box(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  Two tries: if the box does not come up, back out to the overworld with
    //  B (harmless in the party, the box or the overworld) and go again.
    for (int attempt = 1; attempt <= 2; attempt++){
        overworld_to_menu(env.console, context);
        if (!select_menu_tile(env, context, 0, 1)){
            dump_image(env.console, env.program_info(), env.console, "FossilMenuTileUnknown");
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "Could not tell which X menu tile is selected, so the box cannot be opened safely. "
                "Stopping without saving or resetting so you can check the Pokemon by hand.",
                env.console
            );
        }
        pbf_press_button(context, BUTTON_ZL, 160ms, GameSettings::instance().MENU_TO_POKEMON_DELAY0);
        pbf_press_button(context, BUTTON_R, 160ms, 840ms);
        context.wait_for_all_requests();
        //  The stock box detector also wants Pokemon in the box's first row,
        //  so an empty first row is never seen as the box. Accept the box's
        //  frame (the arrows by the box name and the button bar) on its own.
        BoxDetector full;
        const ImageFloatBox left(0.265, 0.09, 0.03, 0.04);
        const ImageFloatBox right(0.650, 0.09, 0.03, 0.04);
        const ImageFloatBox bottom(0.02, 0.97, 0.10, 0.02);
        bool seen = false;
        WallClock deadline = current_time() + std::chrono::seconds(10);
        while (current_time() < deadline){
            VideoSnapshot screen = env.console.video().snapshot();
            if (screen){
                if (full.detect(screen)){
                    seen = true;
                    break;
                }
                if (is_solid(image_stats(extract_box_reference(screen, left)), {0.274119, 0.355324, 0.370557})
                    && is_solid(image_stats(extract_box_reference(screen, right)), {0.274119, 0.355324, 0.370557})
                    && is_solid(image_stats(extract_box_reference(screen, bottom)), {0.190353, 0.327458, 0.482189})
                ){
                    env.log("Box seen by its frame (its first row looks empty).");
                    seen = true;
                    break;
                }
            }
            context.wait_for(std::chrono::milliseconds(200));
        }
        if (seen){
            context.wait_for(std::chrono::milliseconds(500));
            return;
        }
        //  Keep a picture of what was showing instead of the box.
        dump_image(env.console, env.program_info(), env.console, "FossilBoxNotOpen");
        if (attempt == 2){
            break;
        }
        env.log("The box did not open. Backing out with B and trying once more.", COLOR_ORANGE);
        for (int c = 0; c < 6; c++){
            pbf_press_button(context, BUTTON_B, 80ms, 1500ms);
        }
        context.wait_for_all_requests();
    }
    OperationFailedExceptionWithScreenshot::fire(
        ErrorReportMode::NO_ERROR_REPORT,
        "Box system not detected after two tries. Stopping without saving or resetting so "
        "you can check the Pokemon by hand.",
        env.console
    );
}


//  Open the box, read the shiny symbol of the "received"-th Pokemon revived in
//  this run, and come back out. The first lands in "first_slot" of the party,
//  each next one in the next slot; once the party is full the game sends them
//  to the current box, which fills from its first slot.
static bool revived_is_shiny(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    uint8_t first_slot, size_t received
){
    open_box(env, context);
    const Milliseconds scroll = GameSettings::instance().BOX_SCROLL_DELAY0;
    size_t slot = (size_t)first_slot + received;
    std::string where;
    if (slot <= 6){
        pbf_move_right_joystick(context, {-1, 0}, 160ms, scroll);
        for (size_t c = 1; c < slot; c++){
            pbf_move_right_joystick(context, {0, -1}, 160ms, scroll);
        }
        where = "Party slot " + std::to_string(slot);
    }else{
        //  The box opens with the cursor on its first slot: 6 columns, 5 rows.
        size_t index = slot - 7;
        for (size_t c = 0; c < index % 6; c++){
            pbf_move_right_joystick(context, {+1, 0}, 160ms, scroll);
        }
        for (size_t c = 0; c < index / 6; c++){
            pbf_move_right_joystick(context, {0, -1}, 160ms, scroll);
        }
        where = "Box slot " + std::to_string(index + 1);
    }
    pbf_wait(context, 1000ms);
    context.wait_for_all_requests();

    BoxShinyDetector detector;
    VideoOverlaySet set(env.console.overlay());
    detector.make_overlays(set);
    VideoSnapshot screen = env.console.video().snapshot();
    if (!detector.is_panel(screen)){
        dump_image(env.console, env.program_info(), env.console, "FossilNoStatsPanel");
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::NO_ERROR_REPORT,
            "The box's stats panel is not showing, so the shiny symbol cannot be read. "
            "Stopping without saving or resetting so you can check it by hand.",
            env.console
        );
    }
    bool shiny = detector.detect(screen);
    //  Keep a picture of every revived Pokemon's box panel, to compare with the
    //  prediction in the log when a press misses.
    dump_image(env.console, env.program_info(), env.console, "FossilRevived");
    env.log(where + ": " + (shiny ? "SHINY." : "not shiny."), shiny ? COLOR_BLUE : COLOR_PURPLE);
    box_to_overworld(env.console, context);
    return shiny;
}


//  Whether the "Yes / No" box shows after "You have a Fossil for me, yes?".
//  It only does while a fossil is left in the bag.
static bool fossil_question_showing(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    SelectionArrowFinder arrow(env.console.overlay(), ImageFloatBox(0.68, 0.60, 0.17, 0.21), COLOR_GREEN);
    //  Give the box up to 5 seconds to come up before deciding there is none.
    size_t seen = 0;
    size_t looked = 0;
    for (; looked < 20 && seen < 3; looked++){
        context.wait_for(std::chrono::milliseconds(250));
        VideoSnapshot screen = env.console.video().snapshot();
        if (screen && arrow.detect(*screen.frame)){
            seen++;
        }
    }
    env.log("Yes/No arrow seen in " + std::to_string(seen) + " of " + std::to_string(looked) + " frames.");
    return seen >= 3;
}


//  Look for the museum girl's eye near where it should be, using the picture
//  of it the author cropped from the zoomed view. Falls back to the fixed box.
static ImageFloatBox locate_museum_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, const ImageFloatBox& fallback
){
    ImageRGB32 picture;
    try{
        picture = ImageRGB32(RESOURCE_PATH() + "PokemonBDSP/Rng/MuseumGirlEye.png");
    }catch (...){
        env.log("No picture of the museum girl's eye found. Using the fixed box.", COLOR_ORANGE);
        return fallback;
    }
    if (picture.width() == 0 || picture.height() == 0){
        env.log("The picture of the museum girl's eye is empty. Using the fixed box.", COLOR_ORANGE);
        return fallback;
    }
    context.wait_for(std::chrono::milliseconds(500));
    VideoSnapshot snapshot = env.console.video().snapshot();
    if (!snapshot){
        return fallback;
    }
    ImageRGB32 frame = snapshot.frame->scale_to(1920, 1080);

    //  The Switch zoom does not always show the same part of the room, so
    //  search the whole picture below the zoom bar and above the counter.
    const int x_min = 0, x_max = 1920;
    const int y_min = 130, y_max = 760;

    double best = 1e18;
    int best_x = 0, best_y = 0;
    size_t best_w = 0, best_h = 0;
    for (int step = 0; step <= 4; step++){
        double scale = 0.90 + 0.05 * step;
        size_t w = (size_t)std::llround((double)picture.width() * scale);
        size_t h = (size_t)std::llround((double)picture.height() * scale);
        if (w < 4 || h < 4){
            continue;
        }
        ImageRGB32 eye = picture.scale_to(w, h);
        for (int y = y_min; y + (int)h <= y_max; y += 3){
            for (int x = x_min; x + (int)w <= x_max; x += 3){
                double sum = 0;
                size_t count = 0;
                for (size_t r = 0; r < h; r += 2){
                    for (size_t c = 0; c < w; c += 2){
                        uint32_t a = eye.pixel(c, r);
                        uint32_t b = frame.pixel((size_t)x + c, (size_t)y + r);
                        for (int shift = 0; shift < 24; shift += 8){
                            double d = (double)((a >> shift) & 0xff) - (double)((b >> shift) & 0xff);
                            sum += d * d;
                        }
                        count++;
                    }
                }
                double score = sum / (double)(count * 3);
                if (score < best){
                    best = score;
                    best_x = x;
                    best_y = y;
                    best_w = w;
                    best_h = h;
                }
            }
        }
    }
    double rms = std::sqrt(best);
    if (best_w == 0 || rms > 50){
        env.log("Museum girl's eye not found (best difference " + tostr_fixed(rms, 1)
            + "). Using the fixed box.", COLOR_ORANGE);
        return fallback;
    }
    //  The picture is the eye itself; the box is wider, as the capture
    //  trims 18% off each side of the box.
    double box_w = (double)best_w / 0.64;
    double box_h = (double)best_h / 0.64;
    double box_x = (double)best_x - box_w * 0.18;
    double box_y = (double)best_y - box_h * 0.18;
    env.log("Found the museum girl's eye at X " + std::to_string((int)std::llround(box_x))
        + ", Y " + std::to_string((int)std::llround(box_y)) + ", "
        + std::to_string((int)std::llround(box_w)) + "x" + std::to_string((int)std::llround(box_h))
        + " (difference " + tostr_fixed(rms, 1) + ").", COLOR_BLUE);
    return ImageFloatBox(box_x / 1920, box_y / 1080, box_w / 1920, box_h / 1080);
}


void FossilRevivalRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    try{
        run_revival(env, context);
    }catch (OperationCancelledException&){
        throw;
    }catch (...){
        if (SLEEP_WHEN_DONE){
            try{
                fossil_sleep(env, context);
            }catch (...){}
        }
        throw;
    }
    if (SLEEP_WHEN_DONE){
        fossil_sleep(env, context);
    }
}



//
//  The strip along the bottom of the video, like the Static Encounter RNG's: the
//  advance on the left, the target in the middle, the countdown to the final A
//  on the right, each with a smaller line under it.
//
class FossilLiveText{
public:
    void set_text(std::string text, Color color = COLOR_WHITE){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::TEXT;
        m_text = std::move(text);
        m_color = color;
    }
    void set_advance(const AdvanceClock& clock){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::CLOCK_ADVANCE;
        m_clock = clock;
    }
    void set_refinding(){
        Color color;
        std::string last = current(color);
        LockGuard<Mutex> lg(m_lock);
        if (m_mode == Mode::CLOCK_ADVANCE){
            m_text = last + " (re-finding)";
        }else{
            m_text = "Advance: re-finding";
        }
        m_mode = Mode::TEXT;
        m_color = COLOR_CYAN;
    }
    void set_countdown(WallClock press_at){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::COUNTDOWN;
        m_press_at = press_at;
    }

    std::string current(Color& color){
        LockGuard<Mutex> lg(m_lock);
        switch (m_mode){
        case Mode::TEXT:
            color = m_color;
            return m_text;
        case Mode::CLOCK_ADVANCE:
            color = COLOR_CYAN;
            return "Advance " + std::to_string(m_clock.advance_at(current_time()));
        case Mode::COUNTDOWN:{
            double left = std::chrono::duration<double>(m_press_at - current_time()).count();
            if (left < 0){
                left = 0;
            }
            uint64_t minutes = (uint64_t)(left / 60);
            double seconds = left - (double)minutes * 60;
            color = left <= 10 ? COLOR_YELLOW : COLOR_WHITE;
            return "Final A in " + std::to_string(minutes) + ":"
                + (seconds < 10 ? "0" : "") + tostr_fixed(seconds, 1);
        }
        }
        color = COLOR_WHITE;
        return "";
    }

private:
    enum class Mode{
        TEXT,
        CLOCK_ADVANCE,
        COUNTDOWN,
    };
    Mutex m_lock;
    Mode m_mode = Mode::TEXT;
    std::string m_text;
    Color m_color = COLOR_WHITE;
    AdvanceClock m_clock;
    WallClock m_press_at;
};

//  Registers itself as an overlay stat that shows nothing, so the overlay's
//  stats thread calls get_current() about every 100 ms to refresh the texts.
//  A text already on the overlay is never written to: the new message goes
//  into the other of two buffers, added before the old one is removed.
class FossilRngOverlay : public OverlayStat{
public:
    static constexpr double STRIP_WIDTH = 0.77;
    static constexpr double STRIP_HEIGHT = 0.075;
    //  Along the bottom of the video for this program.
    static constexpr double STRIP_TOP = 1.0 - STRIP_HEIGHT - 0.03;   //  clear of the bottom edge

    FossilRngOverlay(VideoOverlay& overlay)
        : m_overlay(overlay)
        , m_slots{
            Slot(0.010, STRIP_TOP + 0.032, 2.0), Slot(0.010, STRIP_TOP + 0.062, 1.6),
            Slot(0.230, STRIP_TOP + 0.032, 2.0), Slot(0.230, STRIP_TOP + 0.062, 1.6),
            Slot(0.560, STRIP_TOP + 0.032, 2.0), Slot(0.560, STRIP_TOP + 0.062, 1.6),
        }
    {
        ImageRGB32 shade(4, 4);
        shade.fill(0xb4000000);     //  black, about 70% opaque
        m_background = std::make_unique<OverlayImageScope>(
            overlay, std::move(shade), ImageFloatBox(0, STRIP_TOP, STRIP_WIDTH, STRIP_HEIGHT)
        );
        advance.set_text("Advance: not found yet", COLOR_CYAN);
        target.set_text("Target: not picked yet");
        countdown.set_text("Final A: not scheduled");
        overlay.add_stat(*this);
    }
    ~FossilRngOverlay(){
        m_overlay.remove_stat(*this);
        for (Slot& slot : m_slots){
            if (slot.shown >= 0){
                remove_buffer(slot, slot.shown);
            }
        }
    }

    FossilLiveText advance;     //  top left
    FossilLiveText status;      //  under it
    FossilLiveText target;      //  top middle
    FossilLiveText details;     //  under it
    FossilLiveText countdown;   //  top right
    FossilLiveText phase;       //  under it

    virtual OverlayStatSnapshot get_current() override{
        FossilLiveText* sources[] = {&advance, &status, &target, &details, &countdown, &phase};
        for (size_t c = 0; c < std::size(m_slots); c++){
            Color color;
            std::string message = sources[c]->current(color);
            if (c % 2 == 1 && color == COLOR_WHITE){
                color = Color(0xffd0d0d0);
            }
            Slot& slot = m_slots[c];
            if (slot.shown >= 0 && message == slot.message && color == slot.color){
                continue;
            }
            slot.message = message;
            slot.color = color;
            int next = slot.shown == 0 ? 1 : 0;
            for (OverlayText& shadow : slot.shadows[next]){
                shadow.message = message;
                m_overlay.add_text(shadow);
            }
            OverlayText& text = slot.buffers[next];
            text.message = std::move(message);
            text.color = color;
            m_overlay.add_text(text);
            if (slot.shown >= 0){
                remove_buffer(slot, slot.shown);
            }
            slot.shown = next;
        }
        return OverlayStatSnapshot();
    }

private:
    static constexpr double OUTLINE_X = 0.0010;
    static constexpr double OUTLINE_Y = 0.0018;
    struct Slot{
        OverlayText shadows[2][4];
        OverlayText buffers[2];
        int shown = -1;
        std::string message;
        Color color;
        Slot(double x, double y, double font_size)
            : shadows{
                {
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y + OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y + OUTLINE_Y, font_size),
                },
                {
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y - OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x - OUTLINE_X, y + OUTLINE_Y, font_size),
                    OverlayText(COLOR_BLACK, "", x + OUTLINE_X, y + OUTLINE_Y, font_size),
                },
            }
            , buffers{
                OverlayText(COLOR_WHITE, "", x, y, font_size),
                OverlayText(COLOR_WHITE, "", x, y, font_size),
            }
        {}
    };
    void remove_buffer(Slot& slot, int index){
        m_overlay.remove_text(slot.buffers[index]);
        for (OverlayText& shadow : slot.shadows[index]){
            m_overlay.remove_text(shadow);
        }
    }

    VideoOverlay& m_overlay;
    std::unique_ptr<OverlayImageScope> m_background;
    Slot m_slots[6];
};

//  "Star, Modest, 28/1/28/22/10/0" for the line under the target.
static std::string fossil_short_result(const BdspPokemonResult& result){
    std::string ret = result.shiny == BdspShiny::None ? "Not shiny" : bdsp_shiny_name(result.shiny);
    ret += ", ";
    ret += bdsp_gender_name(result.gender);
    ret += ", ";
    ret += bdsp_nature_name(result.nature);
    ret += ", ";
    for (size_t c = 0; c < 6; c++){
        if (c > 0){
            ret += "/";
        }
        ret += std::to_string(result.ivs[c]);
    }
    return ret;
}


//  Everything the timed revival needs, read from the settings once.
struct FossilPlan{
    uint8_t npcs = 6;
    BdspStaticTemplate tmpl;
    uint16_t tsv = 0;
    uint8_t synchronize = BDSP_NO_SYNCHRONIZE;
    int64_t offset = 0;
    std::function<bool(const BdspPokemonResult&)> accept;
    FossilApproach approach;
    double latency_seconds = 0;
    double max_wait_minutes = 60;
    bool dry_run = false;
    BlinkRecoveryConfig config;
};

struct AimResult{
    bool have_target = false;
    bool pressed = false;
    uint64_t target = 0;
    uint64_t press_advance = 0;
    BdspPokemonResult result;
};


//  Pick the nearest reachable advance that gives what is wanted, hold until it
//  is time, run the dialogue and press the final A.
static AimResult aim_and_press(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const FossilPlan& plan, BlinkRecovery& recovery, EyeWatch& watch,
    RngStateDisplay& state_display, RngTargetDisplay& target_display,
    FossilRngOverlay& ui
){
    AimResult ret;
    uint8_t npcs = plan.npcs;
    int64_t offset = plan.offset;
    uint64_t now_advance = recovery.clock.advance_at(current_time());
    double approach_seconds = plan.approach.seconds();
    double lead_seconds = approach_seconds + plan.latency_seconds + FOSSIL_SAFETY_SECONDS;
    double seconds_per_advance = recovery.clock.tick_seconds / (double)recovery.clock.npcs;

    //  Leave room for the lead, one re-anchor interval, and the delay itself.
    uint64_t lead_advances = (uint64_t)std::ceil(
        (lead_seconds + std::chrono::duration<double>(plan.config.reanchor_interval).count())
        / seconds_per_advance
    ) + 2 * (uint64_t)npcs;
    int64_t earliest_target = (int64_t)now_advance + (int64_t)lead_advances + offset;
    uint64_t search_min = earliest_target < 0 ? 0 : (uint64_t)earliest_target;
    uint64_t search_max = search_min
        + (uint64_t)(plan.max_wait_minutes * 60.0 / seconds_per_advance);

    BdspStaticSearcher searcher(recovery.state, plan.tmpl, plan.tsv, plan.synchronize);
    env.log("Searching advances " + std::to_string(search_min) + " to "
        + std::to_string(search_max) + ", only those on the watched eye's slot (one in "
        + std::to_string((int)npcs) + ").");
    const uint64_t anchor_at_search = recovery.clock.anchor_advance;
    BdspRngHit hit;
    size_t skipped = 0;
    for (uint64_t from = search_min; from <= search_max;){
        std::vector<BdspRngHit> hits = searcher.scan(from, search_max, plan.accept, true, &context);
        if (hits.empty()){
            break;
        }
        int64_t press = (int64_t)hits[0].advances - offset;
        if (press > 0 && on_watched_slot((uint64_t)press, anchor_at_search, npcs)){
            hit = hits[0];
            ret.have_target = true;
            break;
        }
        skipped++;
        from = hits[0].advances + 1;
    }
    if (!ret.have_target){
        target_display.set_note("Nothing reachable matches within the wait limit.");
        env.log("No advance between " + std::to_string(search_min) + " and "
            + std::to_string(search_max) + " gives what you asked for on a reachable slot ("
            + std::to_string(skipped) + " matches fell between ticks).", COLOR_ORANGE);
        return ret;
    }
    uint64_t target = hit.advances;
    uint64_t press_advance = (uint64_t)((int64_t)target - offset);
    ret.target = target;
    ret.press_advance = press_advance;
    ret.result = hit.result;
    target_display.set_target(hit.result, target);
    if (offset != 0){
        target_display.set_correction(offset);
    }
    double wait_seconds = std::chrono::duration<double>(
        recovery.clock.middle_of_advance(press_advance) - current_time()
    ).count();
    env.log("Target advance " + std::to_string(target) + ": " + hit.result.to_string()
        + (skipped > 0 ? " (" + std::to_string(skipped) + " nearer matches fell between ticks)" : ""),
        COLOR_BLUE);
    env.log("Pressing the final A at advance " + std::to_string(press_advance) + ", in about "
        + tostr_fixed(wait_seconds / 60.0, 1) + " minutes.", COLOR_BLUE);
    ui.target.set_text("Target " + std::to_string(target));
    ui.details.set_text(fossil_short_result(hit.result), hit.result.shiny == BdspShiny::None ? COLOR_WHITE : COLOR_YELLOW);
    ui.advance.set_advance(recovery.clock);
    ui.countdown.set_countdown(recovery.clock.middle_of_advance(press_advance)
        - std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(plan.latency_seconds)));
    ui.phase.set_text("Waiting for the target, re-anchoring on the way");

    //  Hold, re-anchoring on the way, until it is time for the dialogue.
    hold_and_reanchor(
        env, context, watch.watchers, watch.callbacks, recovery, plan.config,
        press_advance, lead_seconds + recovery.clock.tick_seconds / 2, state_display
    );
    if (!on_watched_slot(press_advance, recovery.clock.anchor_advance, npcs)){
        env.log("The re-anchors moved the clock off the watched eye's slot, so the "
            + std::to_string((int)npcs) + " advances per tick do not seem to hold here. "
            "The press may land a few advances off.", COLOR_ORANGE);
    }

    //  The re-anchors may have moved the clock, so aim from the latest one.
    WallClock press_at = recovery.clock.middle_of_advance(press_advance)
        - std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(plan.latency_seconds)
        );
    WallClock approach_at = press_at - std::chrono::duration_cast<WallDuration>(
        std::chrono::duration<double>(approach_seconds)
    );
    ui.advance.set_advance(recovery.clock);
    ui.countdown.set_countdown(press_at);
    ui.phase.set_text("About to press the final A", COLOR_YELLOW);
    if (current_time() > approach_at){
        double late = std::chrono::duration<double>(current_time() - approach_at).count();
        env.log("Running " + tostr_fixed(late, 3) + "s late for the dialogue. The press may "
            "land on a later advance.", COLOR_ORANGE);
    }

    if (plan.dry_run){
        context.wait_until(press_at);
        env.log("Dry run: the final A would have been pressed now, at advance "
            + std::to_string(recovery.clock.advance_at(current_time() + std::chrono::duration_cast<WallDuration>(
                std::chrono::duration<double>(plan.latency_seconds)
            ))) + ".", COLOR_BLUE);
        return ret;
    }

    context.wait_until(approach_at);
    run_approach(env, context, plan.approach);
    if (current_time() > press_at){
        double late = std::chrono::duration<double>(current_time() - press_at).count();
        env.log("The dialogue ran " + tostr_fixed(late, 3) + "s past the press time.", COLOR_ORANGE);
    }
    context.wait_until(press_at);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    ret.pressed = true;
    ui.countdown.set_text("Final A pressed", COLOR_GREEN);
    ui.phase.set_text("Aimed at advance " + std::to_string(press_advance));

    uint64_t seed0 = 0;
    uint64_t seed1 = 0;
    xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
    env.log("Pressed the final A aiming at advance " + std::to_string(press_advance)
        + ". Target " + std::to_string(target) + ": " + hit.result.to_string() + ".", COLOR_BLUE);

    //  For adjusting the Revival Delay: what the advances around the target give.
    env.log("If you got something else, find it below and add (its advance - "
        + std::to_string(target) + ") to Revival Delay. If it is not here, find it in "
        "PokeFinder from seeds " + tostr_hex_padded(16, seed0) + " " + tostr_hex_padded(16, seed1)
        + " and set Revival Delay to (its advance - " + std::to_string(press_advance) + ").");
    uint64_t low = target > FOSSIL_NEIGHBOURS ? target - FOSSIL_NEIGHBOURS : 0;
    for (uint64_t a = low; a <= target + FOSSIL_NEIGHBOURS; a++){
        BdspPokemonResult result = searcher.generate(a);
        int64_t diff = (int64_t)a - (int64_t)target;
        env.log("  Advance " + std::to_string(a) + " (" + (diff > 0 ? "+" : "")
            + std::to_string(diff) + "): " + result.to_string()
            + (a == target ? "  <- target" : ""));
    }
    return ret;
}


static FossilPlan make_plan(
    SingleSwitchProgramEnvironment& env,
    uint8_t npcs, size_t fossil, uint16_t tid, uint16_t sid,
    int64_t offset,
    FossilRevivalRng::ShinyWanted shiny_wanted, uint8_t min_iv, size_t nature_wanted,
    FossilRevivalRng::GenderWanted gender_wanted, FossilRevivalRng::AbilityWanted ability_wanted
){
    FossilPlan plan;
    plan.npcs = npcs;
    if (fossil >= std::size(FOSSIL_PRESETS)){
        fossil = 0;
    }
    plan.tmpl.species = FOSSIL_PRESETS[fossil].display;
    plan.tmpl.level = 1;
    //  Revived fossils get 3 guaranteed perfect IVs (as PokeFinder has it;
    //  confirmed by three test revivals).
    plan.tmpl.guaranteed_ivs = 3;
    plan.tmpl.ability_kind = 3;
    plan.tmpl.gender_ratio = FOSSIL_GENDER_RATIO;
    plan.tmpl.shiny_locked = false;
    plan.tmpl.roamer = false;
    plan.tsv = (uint16_t)((tid ^ sid) >> 4);
    //  Synchronize does not work on revived fossils (a game bug), so it is never applied.
    plan.synchronize = BDSP_NO_SYNCHRONIZE;
    plan.offset = offset;
    env.log(std::string("Reviving ") + FOSSIL_PRESETS[fossil].display + ". The final A is "
        "pressed " + std::to_string(offset) + " advances before the target (Revival Delay). "
        + std::to_string((int)npcs) + " advances per tick at the scientist.", COLOR_BLUE);

    using ShinyWanted = FossilRevivalRng::ShinyWanted;
    using GenderWanted = FossilRevivalRng::GenderWanted;
    using AbilityWanted = FossilRevivalRng::AbilityWanted;
    plan.accept = [=](const BdspPokemonResult& result){
        switch (shiny_wanted){
        case ShinyWanted::SHINY:
            if (result.shiny == BdspShiny::None){
                return false;
            }
            break;
        case ShinyWanted::SQUARE:
            if (result.shiny != BdspShiny::Square){
                return false;
            }
            break;
        default:
            break;
        }
        for (size_t c = 0; c < 6; c++){
            if (result.ivs[c] < min_iv){
                return false;
            }
        }
        if (nature_wanted != FOSSIL_NATURE_NONE && result.nature != nature_wanted){
            return false;
        }
        switch (gender_wanted){
        case GenderWanted::MALE:
            if (result.gender != BdspGender::Male){
                return false;
            }
            break;
        case GenderWanted::FEMALE:
            if (result.gender != BdspGender::Female){
                return false;
            }
            break;
        default:
            break;
        }
        switch (ability_wanted){
        case AbilityWanted::FIRST:
            if (result.ability != 0){
                return false;
            }
            break;
        case AbilityWanted::SECOND:
            if (result.ability != 1){
                return false;
            }
            break;
        default:
            break;
        }
        return true;
    };
    return plan;
}


static void fill_nudge(
    SingleSwitchProgramEnvironment& env, BlinkRecoveryConfig& config,
    FossilRevivalRng::AntiFidget anti_fidget, uint16_t fidget_seconds, uint16_t fidget_gap_ms,
    FossilRevivalRng::KeepAwake keep_awake, uint16_t keep_awake_minutes
){
    using AntiFidget = FossilRevivalRng::AntiFidget;
    using KeepAwake = FossilRevivalRng::KeepAwake;
    config.keep_awake_interval = std::chrono::seconds(fidget_seconds);
    switch (anti_fidget){
    case AntiFidget::PLUS_LEFT:{
        Milliseconds gap(fidget_gap_ms);
        config.nudge = [&env, gap](ProControllerContext& c){
            env.log("Stop fidgeting: + then Left.");
            pbf_press_button(c, BUTTON_PLUS, 80ms, gap);
            pbf_press_dpad(c, DPAD_LEFT, 80ms, 400ms);
        };
        break;
    }
    case AntiFidget::OFF:
        config.keep_awake_interval = std::chrono::seconds(60 * (uint32_t)keep_awake_minutes);
        switch (keep_awake){
        case KeepAwake::ZL:
            config.nudge = [&env](ProControllerContext& c){
                env.log("Keeping the Switch awake: ZL.");
                pbf_press_button(c, BUTTON_ZL, 80ms, 200ms);
            };
            break;
        case KeepAwake::ZR:
            config.nudge = [&env](ProControllerContext& c){
                env.log("Keeping the Switch awake: ZR.");
                pbf_press_button(c, BUTTON_ZR, 80ms, 200ms);
            };
            break;
        case KeepAwake::RIGHT_STICK:
            config.nudge = [&env](ProControllerContext& c){
                env.log("Keeping the Switch awake: right stick.");
                pbf_move_right_joystick(c, {1.0, 0.0}, 80ms, 200ms);
            };
            break;
        default:
            config.nudge = [](ProControllerContext&){};
            break;
        }
        break;
    default:
        break;
    }
}



//
//  Finding the seed at the scientist, the Project_Xs way: the watched NPC
//  takes one of the "npcs" rolls of every tick, so its blinks sit "npcs"
//  advances apart. The state found is the one at the roll of the first blink
//  watched.
//
const size_t HERE_MIN_BLINKS = 40;
const size_t HERE_CONFIRM_BLINKS = 6;
const size_t HERE_MAX_BLINKS = 90;
const Seconds HERE_TIMEOUT = std::chrono::seconds(2400);
const double HERE_SETTLE_SECONDS = 0.8;

static BlinkRecovery fossil_find_seed_here(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    EyeWatch& watch, BlinkCollectionDisplay& display,
    const BlinkRecoveryConfig& config, uint8_t npcs
){
    BlinkRecovery ret;

    CancellableHolder<CancellableScope> subcontext(static_cast<CancellableScope&>(context));
    InferenceSession session(subcontext, env.console, watch.callbacks);

    WallClock deadline = current_time() + HERE_TIMEOUT;
    WallClock next_nudge = current_time() + config.keep_awake_interval;
    double threshold = -1;
    size_t threshold_from = 0;
    size_t last_count = 0;
    size_t logged = 0;
    bool have_candidate = false;
    Xorshift128State candidate;
    size_t candidate_events = 0;

    env.log("Finding the seed from the NPC's blinks, " + std::to_string((int)npcs)
        + " advances per tick. For the first 3 minutes the program learns what a blink looks "
        "like, then logs every blink seen so far at once. About "
        + std::to_string(HERE_MIN_BLINKS) + " blinks are needed.");

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = "no seed found in "
                + std::to_string(HERE_TIMEOUT.count() / 60) + " minutes";
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);
        keep_awake_if_due(context, next_nudge, config.keep_awake_interval, config.nudge);

        std::vector<std::vector<BlinkMatchSample>> matches;
        WallClock origin = WallClock::max();
        if (!collect_blink_matches(watch.watchers, matches, origin)){
            continue;
        }
        //  The threshold is frozen once a candidate exists, so blink numbering stays put.
        if (!have_candidate && (threshold <= 0 || matches[0].size() >= threshold_from + threshold_from / 4)){
            threshold = auto_blink_threshold(matches[0]);
            threshold_from = matches[0].size();
        }
        if (!(threshold > 0)){
            display.set_note("Learning what a blink looks like...");
            continue;
        }

        std::vector<std::vector<BlinkEvent>> streams = build_blink_streams(matches, {threshold}, origin);
        double settled = std::chrono::duration<double>(current_time() - origin).count() - HERE_SETTLE_SECONDS;
        std::vector<BlinkEvent> stream;
        for (const BlinkEvent& event : streams[0]){
            if (event.seconds <= settled){
                stream.emplace_back(event);
            }
        }
        for (size_t c = logged; c < stream.size(); c++){
            std::string text = "NPC blink #" + std::to_string(c + 1) + ": "
                + (stream[c].type == BlinkType::Double
                    ? "double (" + tostr_fixed(stream[c].gap_seconds, 2) + " s apart)"
                    : std::string("single"));
            if (c > 0){
                double gap = stream[c].seconds - stream[c - 1].seconds;
                text += ", " + tostr_fixed(gap, 2) + " s after the last (about "
                    + std::to_string((long long)std::llround(gap / FOSSIL_MEASURED_TICK_SECONDS)) + " ticks)";
            }
            env.log(text + ".");
        }
        logged = std::max(logged, stream.size());
        display.set_progress(stream.size(), HERE_MIN_BLINKS + HERE_CONFIRM_BLINKS);

        if (stream.size() == last_count || stream.size() < HERE_MIN_BLINKS){
            continue;
        }
        last_count = stream.size();
        if (have_candidate && stream.size() < candidate_events + HERE_CONFIRM_BLINKS){
            continue;
        }

        TickFit fit = fit_tick_period(stream);
        double period = fit.period_seconds > 0 ? fit.period_seconds : FOSSIL_MEASURED_TICK_SECONDS;

        std::vector<uint64_t> ticks{0};
        bool bad_gap = false;
        for (size_t c = 1; c < stream.size(); c++){
            long long gap = std::llround((stream[c].seconds - stream[c - 1].seconds) / period);
            if (gap < 1){
                bad_gap = true;
                break;
            }
            ticks.emplace_back(ticks.back() + (uint64_t)gap);
        }

        BlinkSolveResult solved;
        if (bad_gap){
            solved.failure_reason = "two blinks landed on one tick";
        }else{
            std::vector<BlinkSample> samples;
            size_t next = 0;
            for (uint64_t t = 0; t <= ticks.back(); t++){
                BlinkSample sample;
                sample.advance = t * (uint64_t)npcs;
                if (next < ticks.size() && ticks[next] == t){
                    sample.blinked = true;
                    sample.type = stream[next].type;
                    next++;
                }
                samples.emplace_back(sample);
            }
            solved = solve_state_from_samples(samples, nullptr);
        }

        if (!solved.success){
            env.log(std::to_string(stream.size()) + " blinks: no seed yet ("
                + solved.failure_reason + ").");
            if (stream.size() >= HERE_MAX_BLINKS){
                env.log("Starting the blinks over in case one was misread.", COLOR_ORANGE);
                watch.watchers[0]->discard_before(current_time());
                have_candidate = false;
                threshold = -1;
                last_count = 0;
                logged = 0;
            }
            continue;
        }
        if (!have_candidate || !(solved.state == candidate)){
            if (have_candidate){
                env.log("The seed changed as more blinks arrived, so the earlier one was wrong. "
                    "Confirming the new one.", COLOR_ORANGE);
            }else{
                env.log("Provisional seed from " + std::to_string(stream.size()) + " blinks. "
                    "Confirming over " + std::to_string(HERE_CONFIRM_BLINKS) + " more.", COLOR_BLUE);
            }
            have_candidate = true;
            candidate = solved.state;
            candidate_events = stream.size();
            continue;
        }

        ret.state = solved.state;
        ret.clock.anchor_advance = ticks.back() * (uint64_t)npcs;
        ret.clock.anchor_time = origin + std::chrono::duration_cast<WallDuration>(
            std::chrono::duration<double>(stream.back().seconds)
        );
        ret.clock.tick_seconds = period;
        ret.clock.npcs = npcs;
        ret.events = stream.size();
        ret.thresholds = {threshold};
        ret.slots = {0};
        ret.anchor_stream = 0;
        ret.success = true;
        return ret;
    }
}


static void double_home(SingleSwitchProgramEnvironment& env, ProControllerContext& context, const std::string& what){
    pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
    pbf_press_button(context, BUTTON_HOME, 50ms, 1500ms);
    context.wait_for_all_requests();
    env.log("Home twice: " + what + ".");
}


//  The alignment step from Papa Jefe's guide. The press can only land on the
//  watched eye's slot, one advance in "npcs". If the nearest wanted advance is
//  off that slot by r, closing the + box r times (each close is one extra
//  advance) moves the slot onto it. Re-found after each round to check.
//  "seed" is updated to the latest re-find. Returns the advance it is now at.
//  Enough for a shift and its 3-minute re-find while keeping ALIGN_KEEP_SECONDS.
const double ALIGN_LEAD_SECONDS = 540;
const size_t ALIGN_ROUNDS = 5;
//  Once picked, a target is kept while at least this long is left: enough for
//  the shift, a re-find, the talk and the last re-find.
//  The re-find at the "You received" box takes about 3 minutes, so less than
//  this left loses the target there (a 215 s target was lost that way).
const double ALIGN_KEEP_SECONDS = 330;
//  A lined-up target closer than this after the talk is pressed on without
//  re-finding the advance first, since a re-find takes a minute or more.
const double SKIP_REFIND_SECONDS = 90;

static uint64_t line_up_with_target(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const FossilPlan& plan, BlinkRecovery& seed, EyeWatch& watch,
    BlinkCollectionDisplay& display, const Script& shift, uint8_t close_advances,
    bool zoom, uint8_t npcs, FossilRngOverlay& ui, uint64_t& target_out, bool& lined_out
){
    lined_out = false;
    target_out = 0;
    BdspStaticSearcher searcher(seed.state, plan.tmpl, plan.tsv, plan.synchronize);
    int64_t n = (int64_t)npcs;
    bool have_target = false;
    BdspRngHit target;
    for (size_t round = 1; round <= ALIGN_ROUNDS; round++){
        uint64_t now_advance = seed.clock.advance_at(current_time());
        double per_second = (double)npcs / seed.clock.tick_seconds;

        //  Keep the target from the earlier round while there is time for it,
        //  so the shift just made is checked against the same one.
        if (have_target){
            int64_t left = (int64_t)target.advances - plan.offset - (int64_t)now_advance;
            if ((double)left < ALIGN_KEEP_SECONDS * per_second){
                env.log("Line up: target " + std::to_string(target.advances) + " is now too close. "
                    "Picking a new one.", COLOR_ORANGE);
                have_target = false;
            }
        }
        if (!have_target){
            int64_t first = (int64_t)now_advance + (int64_t)(ALIGN_LEAD_SECONDS * per_second) + plan.offset;
            uint64_t from = first < 0 ? 0 : (uint64_t)first;
            uint64_t to = from + (uint64_t)(plan.max_wait_minutes * 60.0 * per_second);
            std::vector<BdspRngHit> hits = searcher.scan(from, to, plan.accept, true, &context);
            if (hits.empty()){
                env.log("Line up: nothing wanted within the wait limit, so nothing to line up with.", COLOR_ORANGE);
                break;
            }
            target = hits[0];
            have_target = true;
        }
        std::vector<BdspRngHit> hits{target};
        int64_t press = (int64_t)hits[0].advances - plan.offset;
        int64_t diff = press - (int64_t)seed.clock.anchor_advance - (int64_t)close_advances;
        int64_t r = ((diff % n) + n) % n;
        env.log("Line up, round " + std::to_string(round) + ": at advance " + std::to_string(now_advance)
            + ", target " + std::to_string(hits[0].advances) + " (" + hits[0].result.to_string()
            + "), remainder " + std::to_string(r) + ".", r == 0 ? COLOR_BLUE : COLOR_ORANGE);
        target_out = hits[0].advances;
        ui.target.set_text("Target " + std::to_string(hits[0].advances));
        ui.details.set_text(fossil_short_result(hits[0].result), COLOR_YELLOW);
        ui.advance.set_advance(seed.clock);
        if (r == 0){
            env.log("Lined up with the target.", COLOR_BLUE);
            ui.phase.set_text("Lined up (remainder 0)", COLOR_GREEN);
            lined_out = true;
            break;
        }
        ui.phase.set_text("Lining up: shifting " + std::to_string(r) + " (round " + std::to_string(round) + ")", COLOR_ORANGE);
        if (zoom){
            double_home(env, context, "zoom off to shift");
        }
        for (int64_t c = 0; c < r; c++){
            run_script(env, context, "Shift by one advance (" + std::to_string(c + 1) + " of "
                + std::to_string(r) + ")", shift);
        }
        if (zoom){
            double_home(env, context, "zoomed in again");
        }
        //  Blinks from before or during the menu are useless now.
        watch.watchers[0]->discard_before(current_time());
        ui.advance.set_refinding();
        uint64_t estimate = seed.clock.advance_at(current_time());
        uint64_t low = estimate > 300 ? estimate - 300 : 0;
        uint64_t high = estimate + 3000;
        BlinkRecovery again = fossil_reidentify(
            env, context, watch.watchers, watch.callbacks, display, plan.config,
            seed.state, low, high, npcs
        );
        if (!again.success){
            env.log("Line up: the advance was not re-found (" + again.failure_reason
                + "). Going on without it.", COLOR_ORANGE);
            break;
        }
        seed = again;
    }
    return seed.clock.advance_at(current_time());
}


//  Fast advance in the Pokedex, as in the Static Encounter RNG: while the
//  nearest wanted advance is more than DEX_CLOSE_SECONDS off, close the + box
//  (A, A), open the Pokedex from the X menu, switch to the Sinnoh dex (R),
//  press Down a number of times, close it (B, B), reopen the + box (+ then
//  Left) and re-find the advance. What a round gives (a fixed part plus a part
//  per press) is learned from the rounds so far. "seed" is updated.
//  Was 8 minutes; raised with ALIGN_LEAD_SECONDS (9 minutes), since a target
//  closer than that is skipped by the line-up.
const double DEX_CLOSE_SECONDS = 12 * 60;
//  Each round aims to land about this far before the final A, leaving room
//  for the line-up (which wants a target at least ALIGN_LEAD_SECONDS off).
const double DEX_AIM_SECONDS = 10 * 60;
//  Re-finding after the Pokedex takes about this long.
const double DEX_REFIND_SECONDS = 120;
const uint64_t DEX_TARGET_MAX = 200000;
const uint64_t DEX_FIRST_SCROLLS = 10;
const Milliseconds DEX_SCROLL_GAP = Milliseconds(250);
//  Priors from the Static Encounter RNG: about 300 a round + 30 a press.
const double DEX_PRIOR_ROUND = 320;
const double DEX_PRIOR_PER_PRESS = 45;

static void fast_advance_in_dex(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const FossilPlan& plan, BlinkRecovery& seed, EyeWatch& watch,
    BlinkCollectionDisplay& display, bool zoom, uint8_t npcs, Milliseconds fidget_gap,
    FossilRngOverlay& ui
){
    BdspStaticSearcher searcher(seed.state, plan.tmpl, plan.tsv, plan.synchronize);
    std::vector<std::pair<double, double>> rounds_seen;    //  (presses, gained from the Pokedex)
    double round_cost = DEX_PRIOR_ROUND;
    double per_press = DEX_PRIOR_PER_PRESS;
    uint64_t scrolls = DEX_FIRST_SCROLLS;

    for (int round = 1; round <= 30; round++){
        double per_second = (double)npcs / seed.clock.tick_seconds;
        uint64_t now_count = seed.clock.advance_at(current_time());
        int64_t first = (int64_t)now_count + (int64_t)(ALIGN_LEAD_SECONDS * per_second) + plan.offset;
        uint64_t from = first < 0 ? 0 : (uint64_t)first;
        std::vector<BdspRngHit> hits = searcher.scan(from, from + DEX_TARGET_MAX, plan.accept, true, &context);
        if (hits.empty()){
            env.log("Fast advance: nothing wanted within " + std::to_string(DEX_TARGET_MAX)
                + " advances, so no fast advance.", COLOR_ORANGE);
            return;
        }
        const BdspRngHit& target = hits[0];
        int64_t press = (int64_t)target.advances - plan.offset;
        double wait_seconds = (double)(press - (int64_t)now_count) / per_second;
        ui.target.set_text("Target " + std::to_string(target.advances) + " (fast advance)");
        ui.details.set_text(fossil_short_result(target.result), COLOR_YELLOW);
        env.log("Fast advance round " + std::to_string(round) + ": at advance " + std::to_string(now_count)
            + ", target " + std::to_string(target.advances) + " (" + target.result.to_string()
            + "), " + tostr_fixed(wait_seconds / 60.0, 1) + " min off.", COLOR_BLUE);
        if (wait_seconds <= DEX_CLOSE_SECONDS){
            env.log("Fast advance: within " + tostr_fixed(DEX_CLOSE_SECONDS / 60.0, 0)
                + " minutes, waiting out the rest.", COLOR_BLUE);
            return;
        }
        double to_go = (double)(press - (int64_t)now_count)
            - per_second * (DEX_REFIND_SECONDS + DEX_AIM_SECONDS);
        double usable = to_go - round_cost;
        if (usable < per_press){
            env.log("Fast advance: too close for another round (a round gives about "
                + std::to_string((int64_t)round_cost) + " + " + tostr_fixed(per_press, 1)
                + " a press), waiting " + tostr_fixed(wait_seconds / 60.0, 1) + " min.", COLOR_BLUE);
            return;
        }
        uint64_t sized = (uint64_t)(usable * 0.95 / per_press);
        scrolls = rounds_seen.empty() ? std::min(scrolls, sized) : sized;
        if (scrolls < 1){
            env.log("Fast advance: less than one Down press left, waiting out the rest.", COLOR_BLUE);
            return;
        }
        if (plan.dry_run){
            env.log("Dry run: would press Down " + std::to_string(scrolls) + " times in the Pokedex.", COLOR_BLUE);
            return;
        }

        ui.phase.set_text("Fast advance round " + std::to_string(round) + ": "
            + std::to_string(scrolls) + " Down presses in the Pokedex", COLOR_ORANGE);
        WallClock round_start = current_time();
        if (zoom){
            double_home(env, context, "zoom off for the Pokedex");
            //  Close the + box.
            pbf_press_button(context, BUTTON_A, 80ms, 800ms);
            pbf_press_button(context, BUTTON_A, 80ms, 800ms);
        }
        pbf_press_button(context, BUTTON_X, 80ms, 1500ms);
        context.wait_for_all_requests();
        if (!select_menu_tile(env, context, 0, 0)){
            pbf_press_button(context, BUTTON_B, 80ms, 1000ms);
            context.wait_for_all_requests();
            throw UserSetupError(env.logger(),
                "Could not find the Pokedex tile in the X menu, so the fast advance stopped "
                "rather than open the wrong menu.");
        }
        pbf_press_button(context, BUTTON_A, 80ms, 3000ms);
        //  From the National Pokedex (mostly empty, advances slowly) to the Sinnoh one.
        pbf_press_button(context, BUTTON_R, 80ms, 1500ms);
        for (uint64_t c = 0; c < scrolls; c++){
            pbf_press_dpad(context, DPAD_DOWN, 80ms, DEX_SCROLL_GAP);
        }
        pbf_press_button(context, BUTTON_B, 80ms, 2000ms);
        pbf_press_button(context, BUTTON_B, 80ms, 2000ms);
        if (zoom){
            pbf_press_button(context, BUTTON_PLUS, 80ms, fidget_gap);
            pbf_press_dpad(context, DPAD_LEFT, 80ms, 1000ms);
            double_home(env, context, "zoomed in again after the Pokedex");
        }
        context.wait_for_all_requests();
        env.log("Fast advance: pressed Down " + std::to_string(scrolls) + " times. Re-finding the advance.");

        //  Blinks from before or during the menu are useless now.
        watch.watchers[0]->discard_before(current_time());
        ui.advance.set_refinding();
        ui.phase.set_text("Fast advance round " + std::to_string(round) + ": re-finding");
        WallClock refind_start = current_time();
        double menu_seconds = std::chrono::duration<double>(refind_start - round_start).count();
        double expect = round_cost + per_press * (double)scrolls;
        uint64_t high = now_count + (uint64_t)(expect * (rounds_seen.empty() ? 4.0 : 2.0))
            + (uint64_t)((menu_seconds + (double)FOSSIL_REIDENTIFY_TIMEOUT.count()) * per_second) + 3000;
        BlinkRecovery again = fossil_reidentify(
            env, context, watch.watchers, watch.callbacks, display, plan.config,
            seed.state, now_count, high, npcs
        );
        if (!again.success){
            throw UserSetupError(env.logger(),
                "Fast advance: the advance was not re-found after the Pokedex ("
                + again.failure_reason + ")."
            );
        }
        seed = again;
        ui.advance.set_advance(seed.clock);
        uint64_t after = seed.clock.advance_at(current_time());
        uint64_t gained = after > now_count ? after - now_count : 0;
        //  Standing still while re-finding also advances it, "npcs" a tick.
        double natural = std::chrono::duration<double>(current_time() - refind_start).count() * per_second;
        double from_dex = std::max((double)gained - natural, 0.0);
        rounds_seen.emplace_back((double)scrolls, from_dex);

        //  Learn the fixed part and the part per press, leaning towards giving
        //  more, since overshooting loses the target.
        size_t n = rounds_seen.size();
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (const auto& r : rounds_seen){
            sx += r.first;
            sy += r.second;
            sxx += r.first * r.first;
            sxy += r.first * r.second;
        }
        double denom = (double)n * sxx - sx * sx;
        double slope = 0;
        if (n >= 2 && denom > 1e-9){
            slope = ((double)n * sxy - sx * sy) / denom;
        }else{
            slope = sy / sx;
        }
        per_press = std::max(slope, 5.0);
        double fixed = DEX_PRIOR_ROUND;
        for (const auto& r : rounds_seen){
            fixed = std::max(fixed, r.second - per_press * r.first);
        }
        round_cost = fixed;
        env.log("Fast advance: now at advance " + std::to_string(after) + ", " + std::to_string(gained)
            + " gained (about " + std::to_string((uint64_t)natural) + " while re-finding), "
            + std::to_string((uint64_t)from_dex) + " from " + std::to_string(scrolls)
            + " Down press(es). A round now looks like about " + std::to_string((int64_t)round_cost)
            + " + " + tostr_fixed(per_press, 1) + " a press.", COLOR_BLUE);
        if (from_dex < 1){
            env.log("Fast advance: the Pokedex does not seem to advance the RNG here. Waiting instead.",
                COLOR_ORANGE);
            return;
        }
    }
}


//  Following Papa Jefe's fossil guide, for every fossil in the bag: from the
//  Oreburgh fly point, walk in, hand the top fossil over, go out and back in,
//  find (or keep) the seed from an NPC's eye, line up, talk to the "You
//  received" box and press A on a shiny advance. Shiny: leave, fly back, save
//  and do the next fossil with the same seed. Miss: close the game, restart.
void FossilRevivalRng::run_revival(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    //  Read every setting up front so a bad one fails before anything is pressed.
    uint8_t npcs = ADVANCES_PER_TICK;
    bool seed_here = SEED_HERE;
    bool zoom = ZOOM_AND_STOP_FIDGET;
    bool every_fossil = FULL_LOOP;
    bool align = ALIGN;
    Xorshift128State given_state;
    if (!seed_here){
        uint64_t seed0 = fossil_parse_seed(env.logger(), "Seed 0", SEED0);
        uint64_t seed1 = fossil_parse_seed(env.logger(), "Seed 1", SEED1);
        given_state = xorshift128_state_from_seed_pair(seed0, seed1);
    }
    Milliseconds gap((uint16_t)DIALOGUE_GAP_MS);
    Milliseconds route_gap((uint16_t)ROUTE_GAP_MS);
    Script walk_in = parse_script(env.logger(), "Walk In", SCRIPT_WALK_IN, route_gap);
    Script hand_over = parse_script(env.logger(), "Hand Over: Up to Yes/No", SCRIPT_HAND_OVER, gap);
    Script hand_over_rest = parse_script(env.logger(), "Hand Over: The Rest", SCRIPT_HAND_OVER_REST, gap);
    Script out_and_back = parse_script(env.logger(), "Go Out and Back In", SCRIPT_OUT_AND_BACK, route_gap);
    Script shift = parse_script(env.logger(), "Shift by One Advance", SCRIPT_SHIFT, gap);
    Script to_received = parse_script(env.logger(), "Talk to the \"You received\" Box", SCRIPT_TO_RECEIVED, gap);
    Script after_revival = parse_script(env.logger(), "After the Final A", SCRIPT_AFTER_REVIVAL, gap);
    Script exit_museum = parse_script(env.logger(), "Leave the Museum", SCRIPT_EXIT, route_gap);
    Script fly_back = parse_script(env.logger(), "Fly Back to Oreburgh", SCRIPT_FLY_BACK, route_gap);
    uint8_t close_advances = CLOSE_ADVANCES;
    uint8_t first_slot = PARTY_SLOT;
    if (to_received.steps.empty() || out_and_back.steps.empty() || hand_over.steps.empty()){
        throw UserSetupError(env.logger(),
            "Fill in Hand Over, Go Out and Back In, and Talk to the \"You received\" Box."
        );
    }
    if (align && shift.steps.empty()){
        throw UserSetupError(env.logger(), "Fill in Shift by One Advance, or turn Line Up With the Target off.");
    }

    FossilPlan plan = make_plan(
        env, npcs, FOSSIL.current_value(), TID, SID,
        REVIVAL_DELAY, SHINY_WANTED, MIN_IV, NATURE_WANTED.current_value(),
        GENDER_WANTED, ABILITY_WANTED
    );
    plan.latency_seconds = (double)PRESS_LATENCY_MS / 1000.0;
    plan.max_wait_minutes = (double)MAX_WAIT_MINUTES;
    plan.dry_run = DRY_RUN;
    plan.config.npcs = npcs;
    fill_nudge(env, plan.config, ANTI_FIDGET, FIDGET_EVERY_SECONDS, FIDGET_GAP_MS,
        KEEP_AWAKE, KEEP_AWAKE_MINUTES);
    if (every_fossil && SHINY_WANTED == ShinyWanted::ANY){
        env.log("Shiny is set to Any, so the box check will restart on anything that is not "
            "shiny. Set Shiny to Shiny to keep only shinies.", COLOR_ORANGE);
    }

    FossilRngOverlay ui(env.console.overlay());

    uint16_t max_attempts = every_fossil ? (uint16_t)MAX_ATTEMPTS : (uint16_t)1;
    size_t received = 0;            //  Shinies kept (and saved) in this run.
    bool need_reset = false;        //  The last attempt missed; reload the save first.
    bool have_seed = false;         //  The RNG has not been reset since the last hit.
    Xorshift128State kept_state;
    uint64_t kept_advance = 0;
    WallClock kept_time = current_time();
    double kept_tick = FOSSIL_MEASURED_TICK_SECONDS;
    bool used_given = false;

    for (size_t fossil_number = 1; ; fossil_number++){
        bool got_it = false;
        for (uint16_t attempt = 1; attempt <= max_attempts; attempt++){
            env.log("Fossil " + std::to_string(fossil_number) + ", attempt " + std::to_string(attempt)
                + " of " + std::to_string(max_attempts) + ". Shinies so far: " + std::to_string(received) + ".",
                COLOR_BLUE);
            COLLECTION_DISPLAY.reset();
            STATE_DISPLAY.reset();
            TARGET_DISPLAY.reset();
            ui.status.set_text("Fossil " + std::to_string(fossil_number) + ", attempt "
                + std::to_string(attempt) + ", shinies " + std::to_string(received));
            ui.target.set_text("Target: not picked yet");
            ui.details.set_text("");
            ui.countdown.set_text("Final A: not scheduled");

            if (need_reset){
                ui.phase.set_text("Closing the game and restarting", COLOR_ORANGE);
                if (!seed_here){
                    throw UserSetupError(env.logger(),
                        "Missed with fixed seeds. A restart gives a new seed: enter new seeds, or "
                        "turn on Find the Seed Here."
                    );
                }
                env.log("Closing the game and restarting from the save at the Oreburgh fly point.");
                go_home(env.console, context);
                if (!reset_game_from_home(env, env.console, context, ConsoleSettings::instance().TOLERATE_SYSTEM_UPDATE_MENU_FAST)){
                    OperationFailedExceptionWithScreenshot::fire(
                        ErrorReportMode::NO_ERROR_REPORT,
                        "The game did not come back after closing it.",
                        env.console
                    );
                }
                context.wait_for(std::chrono::seconds(2));
                need_reset = false;
                have_seed = false;
            }

            //  1. To the scientist, hand the top fossil over, out and back in.
            ui.phase.set_text("Walking in and handing the fossil over");
            if (!walk_in.steps.empty()){
                run_script(env, context, "Walk in", walk_in);
            }
            run_script(env, context, "Hand over, up to Yes/No", hand_over);
            if (!fossil_question_showing(env, context)){
                pbf_press_button(context, BUTTON_B, 80ms, 800ms);
                pbf_press_button(context, BUTTON_B, 80ms, 800ms);
                pbf_press_button(context, BUTTON_B, 80ms, 800ms);
                context.wait_for_all_requests();
                env.log("No Yes/No after \"You have a Fossil for me, yes?\": no fossils left. "
                    "Done, " + std::to_string(received) + " shiny fossil(s) revived in this run.", COLOR_BLUE);
                return;
            }
            run_script(env, context, "Hand over, the rest", hand_over_rest);
            run_script(env, context, "Go out and back in", out_and_back);
            context.wait_for(std::chrono::seconds(1));

            //  2. Zoom in on the NPC's eye.
            if (zoom){
                pbf_press_button(context, BUTTON_PLUS, 80ms, 600ms);
                pbf_press_dpad(context, DPAD_LEFT, 80ms, 1000ms);
                double_home(env, context, "zoomed in, after + then Left to stop the fidget");
            }
            ImageFloatBox box = BUILT_IN_EYE ? locate_museum_eye(env, context, eye_box()) : eye_box();
            EyeWatch watch;
            make_eye_watch(env, context, watch, box, PLAYER_MODEL.model_number(),
                EYE_SOURCE == EyeSource::CAPTURE, "NPC");

            //  3. Where the RNG is: the kept seed, a new one, or the given one.
            BlinkRecovery recovery;
            if (have_seed){
                ui.advance.set_text("Advance: re-finding (kept seed)", COLOR_CYAN);
                ui.phase.set_text("Re-finding the advance from the kept seed");
                double elapsed_ticks = std::chrono::duration<double>(current_time() - kept_time).count() / kept_tick;
                uint64_t low = kept_advance > 300 ? kept_advance - 300 : 0;
                uint64_t high = kept_advance + (uint64_t)((elapsed_ticks + 300) * (double)npcs * 3.0) + 5000;
                env.log("Keeping the seed from the last shiny. Re-finding the advance between "
                    + std::to_string(low) + " and " + std::to_string(high) + ".");
                recovery = fossil_reidentify(
                    env, context, watch.watchers, watch.callbacks, COLLECTION_DISPLAY, plan.config,
                    kept_state, low, high, npcs
                );
                if (!recovery.success){
                    env.log("The advance was not re-found from the kept seed (" + recovery.failure_reason
                        + "). Finding a new seed.", COLOR_ORANGE);
                    have_seed = false;
                }
            }
            if (!have_seed){
                if (seed_here){
                    ui.advance.set_text("Advance: finding the seed", COLOR_CYAN);
                    ui.phase.set_text("Finding the seed (about 46 blinks)");
                    BlinkRecovery seed = fossil_find_seed_here(env, context, watch, COLLECTION_DISPLAY, plan.config, npcs);
                    if (!seed.success){
                        throw UserSetupError(env.logger(),
                            "Gave up finding the seed: " + seed.failure_reason + ". Check the eye box "
                            "sits on the girl's eye (zoomed in) and that Advances Per Tick is 6."
                        );
                    }
                    recovery = seed;
                }else if (!used_given){
                    used_given = true;
                    recovery = fossil_reidentify(
                        env, context, watch.watchers, watch.callbacks, COLLECTION_DISPLAY, plan.config,
                        given_state, 0, (uint64_t)SEARCH_MAX, npcs
                    );
                    if (!recovery.success){
                        throw UserSetupError(env.logger(),
                            "Gave up re-finding the advance from the given seeds: " + recovery.failure_reason + "."
                        );
                    }
                }else{
                    throw UserSetupError(env.logger(), "Turn on Find the Seed Here to keep going.");
                }
            }
            {
                uint64_t seed0 = 0;
                uint64_t seed1 = 0;
                xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
                env.log("PokeFinder seeds: " + tostr_hex_padded(16, seed0) + " "
                    + tostr_hex_padded(16, seed1), COLOR_BLUE);
            }
            STATE_DISPLAY.set_state(recovery.state, recovery.clock.advance_at(current_time()));
            STATE_DISPLAY.set_confidence_unique();
            ui.advance.set_advance(recovery.clock);

            //  4a. A far-off target: fast advance in the Pokedex first.
            fast_advance_in_dex(
                env, context, plan, recovery, watch, COLLECTION_DISPLAY, zoom, npcs,
                Milliseconds((uint16_t)FIDGET_GAP_MS), ui
            );
            STATE_DISPLAY.set_state(recovery.state, recovery.clock.advance_at(current_time()));
            ui.advance.set_advance(recovery.clock);

            //  4. Line up with the nearest wanted advance (+ then Left, exit).
            uint64_t lined_target = 0;
            bool lined = false;
            if (align){
                line_up_with_target(
                    env, context, plan, recovery, watch, COLLECTION_DISPLAY,
                    shift, close_advances, zoom, npcs, ui, lined_target, lined
                );
                ui.advance.set_advance(recovery.clock);
            }

            //  5. Close the box, talk to the "You received" box, zoom in again.
            if (zoom){
                double_home(env, context, "zoom off");
                pbf_press_button(context, BUTTON_A, 80ms, 800ms);
                pbf_press_button(context, BUTTON_A, 80ms, 800ms);
                context.wait_for_all_requests();
            }
            WallClock talk_start = current_time();
            uint64_t talk_advance = recovery.clock.advance_at(talk_start);
            ui.phase.set_text("Talking to the \"You received\" box");
            run_script(env, context, "Talk to the \"You received\" box", to_received);
            if (zoom){
                double_home(env, context, "zoomed in again");
            }

            //  6. Re-find the advance at the "You received" box, unless the
            //     lined-up target is too close for a re-find (it takes a minute
            //     or more); then aim straight from the line-up clock, moved on
            //     by the advance the box close adds.
            BlinkRecovery at_box;
            bool skip_refind = false;
            if (lined){
                BlinkRecovery moved = recovery;
                moved.clock.anchor_advance += close_advances;
                int64_t left = (int64_t)lined_target - plan.offset - (int64_t)moved.clock.advance_at(current_time());
                double left_seconds = (double)left * moved.clock.tick_seconds / (double)npcs;
                if (left_seconds < SKIP_REFIND_SECONDS){
                    env.log("Lined-up target " + std::to_string(lined_target) + " is " + tostr_fixed(left_seconds, 0)
                        + " s away, too close to re-find first. Going straight to the final A.", COLOR_BLUE);
                    at_box = moved;
                    skip_refind = true;
                }
            }
            if (!skip_refind){
                watch.watchers[0]->discard_before(current_time());
                ui.advance.set_refinding();
                ui.phase.set_text("Re-finding the advance at the \"You received\" box");
                double talk_ticks = std::chrono::duration<double>(current_time() - talk_start).count()
                    / recovery.clock.tick_seconds;
                uint64_t low = talk_advance > 300 ? talk_advance - 300 : 0;
                uint64_t high = talk_advance + (uint64_t)((talk_ticks + 120) * (double)npcs * 2.0) + 2000;
                at_box = fossil_reidentify(
                    env, context, watch.watchers, watch.callbacks, COLLECTION_DISPLAY, plan.config,
                    recovery.state, low, high, npcs
                );
                if (!at_box.success){
                    env.log("The advance was not re-found at the \"You received\" box ("
                        + at_box.failure_reason + "). Restarting.", COLOR_ORANGE);
                    if (zoom){
                        //  The Home screen is not recognised while zoomed in.
                        double_home(env, context, "zoom off before restarting");
                    }
                    need_reset = true;
                    continue;
                }
            }
            STATE_DISPLAY.set_state(at_box.state, at_box.clock.advance_at(current_time()));
            ui.advance.set_advance(at_box.clock);

            //  7. A on the target.
            AimResult aim = aim_and_press(env, context, plan, at_box, watch, STATE_DISPLAY, TARGET_DISPLAY, ui);
            if (!aim.have_target){
                env.log("Nothing wanted within the wait limit. Restarting for a new seed.", COLOR_ORANGE);
                if (zoom){
                    //  The Home screen is not recognised while zoomed in.
                    double_home(env, context, "zoom off before restarting");
                }
                need_reset = true;
                continue;
            }
            if (!aim.pressed){
                env.log("Dry run: stopping here.", COLOR_BLUE);
                return;
            }
            if (zoom){
                double_home(env, context, "zoom off");
            }
            if (!every_fossil){
                env.log("Take it from here: finish the dialogue and check its summary.", COLOR_BLUE);
                return;
            }

            //  8. Finish the dialogue and check it.
            ui.phase.set_text("Finishing the dialogue and checking for a shiny");
            run_script(env, context, "After the final A", after_revival);
            context.wait_for(std::chrono::seconds(1));
            if (!revived_is_shiny(env, context, first_slot, received)){
                env.log("Not shiny. The target was " + aim.result.to_string() + ", so the press "
                    "missed: check the advances listed above to adjust Revival Delay. Restarting.",
                    COLOR_ORANGE);
                need_reset = true;
                continue;
            }

            //  9. Shiny: leave, fly back to Oreburgh, save. Keep the seed.
            received++;
            ui.phase.set_text("SHINY! Leaving, flying back and saving", COLOR_GREEN);
            ui.status.set_text("Fossil " + std::to_string(fossil_number) + " done, shinies "
                + std::to_string(received), COLOR_GREEN);
            env.log("Shiny! Target was advance " + std::to_string(aim.target) + ": "
                + aim.result.to_string() + ".", COLOR_BLUE);
            if (!exit_museum.steps.empty()){
                run_script(env, context, "Leave the museum", exit_museum);
            }
            if (!fly_back.steps.empty()){
                run_script(env, context, "Fly back to Oreburgh", fly_back);
            }
            save_game(env.console, context);
            context.wait_for_all_requests();
            env.log("Saved. " + std::to_string(received) + " shiny fossil(s) so far.", COLOR_BLUE);
            {
                //  Move the setting on, so a later run starts at the next free slot.
                size_t next_slot = (size_t)first_slot + received;
                if (next_slot <= 36){
                    PARTY_SLOT.set((uint8_t)next_slot);
                    env.log("First Free Party Slot is now " + std::to_string(next_slot) + ".", COLOR_BLUE);
                }else{
                    env.log("The party and the box's 30 slots are full. Stopping: empty them and set "
                        "First Free Party Slot before the next run.", COLOR_ORANGE);
                    return;
                }
            }
            have_seed = true;
            kept_state = at_box.state;
            kept_tick = at_box.clock.tick_seconds;
            //  The last advance actually seen. After the A the scenes change and the
            //  rate is unknown, so the next search starts here and reaches far.
            kept_time = at_box.clock.anchor_time;
            kept_advance = at_box.clock.anchor_advance;
            got_it = true;
            break;
        }
        if (!got_it){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "No shiny after " + std::to_string(max_attempts) + " attempts on fossil "
                    + std::to_string(fossil_number) + ".",
                env.console
            );
        }
    }
}




}
}
}
