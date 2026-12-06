/*  BDSP Starter RNG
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
#include <memory>
#include <queue>
#include <string>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/ImageTools/ImageBoxes.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "GameConsole/Framework/ConsoleSystemSession.h"
#include "CommonTools/Async/InferenceSession.h"
#include "CommonTools/Images/ImageFilter.h"
#include "CommonTools/Images/SolidColorTest.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_SelectionArrow.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "NintendoSwitch/NintendoSwitch_Settings.h"
#include "NintendoSwitch/Programs/NintendoSwitch_GameEntry.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameEntry.h"
#include "Pokemon/Pokemon_BdspRng.h"
#include "Pokemon/Pokemon_DataTypes.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkExtraction.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkScenes.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP/Inference/ShinyDetection/PokemonBDSP_ShinyEncounterDetector.h"
#include "PokemonBDSP_AdvanceClock.h"
#include "PokemonBDSP_BlinkModel.h"
#include "PokemonBDSP_BlinkRecovery.h"
#include "PokemonBDSP_BlinkSeedFinder.h"
#include "PokemonBDSP_RngScripts.h"
#include "PokemonBDSP_StateReidentifier.h"
#include "PokemonBDSP_StarterRng.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//  Used only if too few blinks have arrived to fit the tick.
const double STARTER_MEASURED_TICK_SECONDS = 1.0197;

const size_t STARTER_REIDENTIFY_MIN_BLINKS = 8;
const size_t STARTER_FAILURES_BEFORE_TRIM = 3;
const Seconds STARTER_REIDENTIFY_TIMEOUT = std::chrono::seconds(1200);

//  Time left after re-finding the advance before the timeline A can be pressed:
//  the presses to the "Professor" box, one re-anchor, and some slack.
const double STARTER_MIN_SECONDS_TO_TIMELINE = 12.0;

//  How early the hold hands over before the timeline A.
const double STARTER_HOLD_LEAD_SECONDS = 1.0;
const double STARTER_PROFESSOR_LEAD_SECONDS = 200.0;  //  go to the Professor box this long before the timeline A

//  Candidate targets tried before giving up on a search window.
const size_t STARTER_MAX_CANDIDATES = 400;

const size_t STARTER_NATURE_COUNT = 25;
const size_t STARTER_NATURE_NONE = 25;

//  Starters are gifts: level 5, no guaranteed IVs, either regular ability,
//  seven males to one female, not shiny locked.
const uint8_t STARTER_LEVEL = 5;
const uint8_t STARTER_GENDER_RATIO = 31;

//  Moving the briefcase cursor, as the Starter Reset program does it.
const Milliseconds BRIEFCASE_RIGHT_HOLD = 160ms;
const Milliseconds BRIEFCASE_RIGHT_GAP = 840ms;


//  the author's route, from facing the Switch in the bedroom with its text box open
//  (the first A closes it) to Barry's "What was that about those two?" at Lake
//  Verity, with nothing pressed after it. Short form, as in the Route Tester.
const char* STARTER_OPEN_BOX_ROUTE = "A W1500";

//  The same route with its text boxes read instead of timed: walk, talk until
//  the boxes stop, walk, then talk until Barry's line is on screen.
const char* STARTER_WALK_TO_MOM = "A R2000 D1900 L1100 D2300 L2500 U6000 R200 U2200";
const char* STARTER_WALK_TO_LAKE = "U400 L8000 U600 L300 U2300";
const char* STARTER_BARRY_LINE = "thosetwo|whatwasthat";   //  "What was that about those two?" ("|" = or)
const char* STARTER_PROFESSOR_LINE = "heardthem|themsay|sayprofessor|sayprof";    //  "I heard them say Professor..."
const char* STARTER_BRIEFCASE_LINE = "whatsgoingon|whatsgoing|goingon";      //  "What's going on?": the briefcase A
const char* STARTER_CHOOSE_LINE = "whichone|doyouwant";                     //  "Which one do you want, then?"
//  True if the "Which one do you want, then?" box must be closed with A before
//  the cursor moves.
const bool STARTER_A_ON_CHOOSE_BOX = false;

const char* STARTER_BEDROOM_TO_LAKE_ROUTE =
    "A R2000 D1900 L1100 D2300 L2500 U6000 R200 U2200 W3000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 U400 L8000 U600 L300 U2300 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W1000 A100 W2000 A100 W4000 A100";
const Milliseconds STARTER_ROUTE_GAP = Milliseconds(400);


static IntegerEnumDropdownDatabase make_starter_nature_database(const std::string& none_label){
    IntegerEnumDropdownDatabase database;
    database.add(STARTER_NATURE_NONE, "none", none_label);
    for (size_t c = 0; c < STARTER_NATURE_COUNT; c++){
        std::string name = bdsp_nature_name((uint8_t)c);
        std::string slug = name;
        for (char& ch : slug){
            ch = (char)std::tolower((unsigned char)ch);
        }
        database.add(c, slug, name);
    }
    return database;
}

static const EnumDropdownDatabase<StarterRng::EyeSource>& starter_eye_source_database(){
    static const EnumDropdownDatabase<StarterRng::EyeSource> database({
        {StarterRng::EyeSource::CAPTURE, "capture", "Capture Barry's eye from the screen"},
        {StarterRng::EyeSource::STOCK, "stock", "Stock Lake Verity image of Barry"},
    });
    return database;
}

static const EnumDropdownDatabase<StarterRng::EyeSource>& starter_bedroom_eye_database(){
    static const EnumDropdownDatabase<StarterRng::EyeSource> database({
        {StarterRng::EyeSource::CAPTURE, "capture", "Capture your eye from the screen"},
        {StarterRng::EyeSource::STOCK, "stock", "Stock bedroom image for the Player Model above"},
    });
    return database;
}

static const EnumDropdownDatabase<StarterRng::Starter>& starter_database(){
    static const EnumDropdownDatabase<StarterRng::Starter> database({
        {StarterRng::Starter::TURTWIG,  "turtwig",  "Turtwig (left)"},
        {StarterRng::Starter::CHIMCHAR, "chimchar", "Chimchar (middle)"},
        {StarterRng::Starter::PIPLUP,   "piplup",   "Piplup (right)"},
    });
    return database;
}

static const EnumDropdownDatabase<StarterRng::ShinyWanted>& starter_shiny_database(){
    static const EnumDropdownDatabase<StarterRng::ShinyWanted> database({
        {StarterRng::ShinyWanted::ANY,    "any",    "Any"},
        {StarterRng::ShinyWanted::SHINY,  "shiny",  "Shiny (star or square)"},
        {StarterRng::ShinyWanted::SQUARE, "square", "Square shiny only"},
    });
    return database;
}



StarterRng_Descriptor::StarterRng_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:StarterRng",
        STRING_POKEMON + " BDSP", "Starter RNG",
        "",
        "Start in the Lake Verity cutscene, stopped on Barry's \"What was that about those "
        "two?\". Re-finds the advance from Barry's blinks with your bedroom seeds, picks the "
        "nearest shiny starter, then plays the Project_Xs starter timeline: Starly, briefcase "
        "and the final A, each pressed on time.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}



StarterRng::StarterRng(GameConsole::ConsoleSystemSession& system)
    : m_system(system)
    , m_start_here(
        "<b>Where to start:</b> load the save in your bedroom (saved there, autosave off, "
        "text speed fast) and stand facing the Switch in the room; its text box keeps your "
        "character from fidgeting (the program presses A for this). With Find the Seed in the Bedroom on, start here: the "
        "program finds the seed from your blinks, then either walks to Lake Verity (Walk to "
        "Lake Verity) or waits while you play there yourself. With it off, enter the seeds "
        "and start on Barry's line \"What was that about those two?\" at the lake."
    )
    , m_section_bedroom("<font size=4><b>Bedroom seed:</b></font>")
    , FIND_SEED_IN_BEDROOM(
        "<b>Find the Seed in the Bedroom:</b><br>Start in the bedroom, talking to the "
        "Switch, and find the seed from your character's blinks (as the Bedroom Seed Finder "
        "does). Off: use Seed 0 and Seed 1 below and start at the lake.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , PLAYER_MODEL()
    , BEDROOM_EYE_SOURCE(
        "<b>Bedroom Eye Image:</b>",
        starter_bedroom_eye_database(),
        LockMode::LOCK_WHILE_RUNNING,
        EyeSource::CAPTURE
    )
    , BEDROOM_EYE_X(
        "<b>Bedroom Eye Box X (px):</b><br>Left edge of the box around your character's eye "
        "while talking to the Switch, in 1920x1080 pixels. Shows in yellow on the video.",
        LockMode::LOCK_WHILE_RUNNING,
        904, 0, 1919
    )
    , BEDROOM_EYE_Y(
        "<b>Bedroom Eye Box Y (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        486, 0, 1079
    )
    , BEDROOM_EYE_WIDTH(
        "<b>Bedroom Eye Box Width (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        41, 4, 400
    )
    , BEDROOM_EYE_HEIGHT(
        "<b>Bedroom Eye Box Height (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        53, 4, 400
    )
    , WALK_TO_LAKE(
        "<b>Walk to Lake Verity:</b><br>After the seed, close the Switch text box and walk "
        "the built-in route to Barry's line \"What was that about those two?\" at the lake "
        "(through the house, Barry's house and Route 201, about 90 seconds). Off: the "
        "program logs the seed, then gives you the time below to play there yourself before "
        "it starts watching Barry.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , READ_TEXT_BOXES(
        "<b>Read the Text Boxes:</b><br>On the walk, press A only while a text box is on "
        "screen and its text has finished, and stop when Barry's \"What was that about "
        "those two?\" is read, instead of the fixed waits and A presses. Off: the timed route.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , WAIT_FOR_YOU_SECONDS(
        "<b>Time to Play There Yourself (s):</b><br>With the walk off: how long after the "
        "seed the program waits before it watches Barry's eye. Be on his line by then.",
        LockMode::LOCK_WHILE_RUNNING,
        240, 10, 3600
    )
    , m_section_watch("<font size=4><b>Barry's blinks:</b></font>")
    , SEED0(
        false,
        "<b>Seed 0 (bedroom finder off):</b><br>The first seed from the bedroom, in hex (PokeFinder's Seed 0, "
        "Project_Xs's first S[0-1] line).",
        LockMode::LOCK_WHILE_RUNNING,
        "", "0123456789abcdef"
    )
    , SEED1(
        false,
        "<b>Seed 1 (bedroom finder off):</b><br>The second seed from the bedroom, in hex.",
        LockMode::LOCK_WHILE_RUNNING,
        "", "0123456789abcdef"
    )
    , SEARCH_MIN(
        "<b>Search From:</b><br>The fewest advances that could have passed since the seeds "
        "were found.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 100000000
    )
    , SEARCH_MAX(
        "<b>Search Up To:</b><br>The most advances that could have passed since the seeds "
        "were found. Walking from the bedroom to the lake is usually around 10,000.",
        LockMode::LOCK_WHILE_RUNNING,
        100000, 100, 100000000
    )
    , ADVANCES_PER_TICK(
        "<b>Advances per Tick:</b><br>The player and Barry each draw once a tick, so 2 "
        "(Project_Xs's config_starter has \"npc\": 1, i.e. one NPC besides the player).",
        LockMode::LOCK_WHILE_RUNNING,
        2, 1, 8
    )
    , EYE_SOURCE(
        "<b>Barry's Eye Image:</b><br>Capturing it fits your own capture card and lighting.",
        starter_eye_source_database(),
        LockMode::LOCK_WHILE_RUNNING,
        EyeSource::CAPTURE
    )
    , EYE_X(
        "<b>Eye Box X (px):</b><br>Left edge of the box around one of Barry's eyes, in "
        "1920x1080 pixels. The default is where Barry stands in the cutscene (Project_Xs's "
        "config_starter box). The box shows in red on the video.",
        LockMode::LOCK_WHILE_RUNNING,
        1060, 0, 1919
    )
    , EYE_Y(
        "<b>Eye Box Y (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        489, 0, 1079
    )
    , EYE_WIDTH(
        "<b>Eye Box Width (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        41, 4, 400
    )
    , EYE_HEIGHT(
        "<b>Eye Box Height (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        41, 4, 400
    )
    , m_section_pokemon("<font size=4><b>Starter:</b></font>")
    , STARTER(
        "<b>Starter:</b>",
        starter_database(),
        LockMode::LOCK_WHILE_RUNNING,
        Starter::CHIMCHAR
    )
    , TID(
        "<b>TID (optional):</b><br>Shininess does not depend on your IDs for a starter, so "
        "these only change the PID that is logged.",
        LockMode::LOCK_WHILE_RUNNING,
        0
    )
    , SID("<b>SID (optional):</b>", LockMode::LOCK_WHILE_RUNNING, 0)
    , m_section_filter("<font size=4><b>What you want:</b></font>")
    , SHINY_WANTED(
        "<b>Shiny:</b>",
        starter_shiny_database(),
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
        make_starter_nature_database("Any"),
        LockMode::LOCK_WHILE_RUNNING,
        STARTER_NATURE_NONE
    )
    , MAX_WAIT_MINUTES(
        "<b>Longest Wait (minutes):</b><br>Only targets this close are considered. Advances "
        "pass at about two a second here, so 30 minutes is about 3,500.",
        LockMode::LOCK_WHILE_RUNNING,
        30, 1, 1440
    )
    , m_section_timeline("<font size=4><b>Timeline (Project_Xs config_starter):</b></font>")
    , TIMELINE_LEAD(
        "<b>Timeline Lead:</b><br>The timeline A is pressed about this many advances before "
        "the target (Papa Jefe uses 200). At least 160.",
        LockMode::LOCK_WHILE_RUNNING,
        200, 160, 2000
    )
    , FINAL_OFFSET(
        "<b>Final A Offset:</b><br>The final presses start when the timeline shows the target "
        "minus this (Papa Jefe started at 63 and moved to 64). If you get a later advance than "
        "the target, raise it by the difference; if earlier, lower it.",
        LockMode::LOCK_WHILE_RUNNING,
        63, 0, 1000
    )
    , STARLY_ADVANCES(
        "<b>Advances When the Starly Arrive:</b><br>Project_Xs's advance_delay.",
        LockMode::LOCK_WHILE_RUNNING,
        41, 0, 1000
    )
    , BRIEFCASE_ADVANCES(
        "<b>Advances When the Briefcase Opens:</b><br>Project_Xs's advance_delay_2.",
        LockMode::LOCK_WHILE_RUNNING,
        48, 0, 1000
    )
    , BRIEFCASE_AFTER_BLINKS(
        "<b>Briefcase After This Many Starly Blinks:</b><br>Project_Xs counts down 10 Starly "
        "blinks before the A that opens the briefcase.",
        LockMode::LOCK_WHILE_RUNNING,
        10, 1, 50
    )
    , POKEMON_NPCS(
        "<b>Blinking Pokemon:</b><br>Project_Xs's pokemon_npc: the two Starly.",
        LockMode::LOCK_WHILE_RUNNING,
        2, 1, 6
    )
    , m_section_presses("<font size=4><b>Presses:</b></font>")
    , TIMELINE_PRESS_DELAY_MS(
        "<b>Timeline A Delay (ms):</b><br>How long after the tick the timeline A is pressed "
        "(Project_Xs starts its timer on the tick and you press when it reads 0).",
        LockMode::LOCK_WHILE_RUNNING,
        300, 0, 900
    )
    , SCRIPT_AFTER_STARLY(
        false,
        "<b>After the Timeline A:</b><br>The one text box between the Starly arriving and the "
        "briefcase A (Papa Jefe presses A once and waits). Same steps as above.",
        LockMode::LOCK_WHILE_RUNNING,
        "W4000 A", "W4000 A"
    )
    , BRIEFCASE_PRESS_DELAY_MS(
        "<b>Briefcase A Delay (ms):</b><br>How long after the last counted Starly blink the A "
        "that opens the briefcase is pressed.",
        LockMode::LOCK_WHILE_RUNNING,
        250, 0, 3000
    )
    , BRIEFCASE_OPEN_MS(
        "<b>Briefcase Opening Time (ms):</b><br>Wait after the briefcase A before moving the "
        "cursor to your starter.",
        LockMode::LOCK_WHILE_RUNNING,
        4000, 500, 20000
    )
    , YES_PROMPT_TIMEOUT_MS(
        "<b>Yes/No Wait (ms):</b><br>After the A on your starter, the longest the program "
        "waits for the Yes/No arrow (it checks the text box names your starter) before it "
        "presses Up and A anyway.",
        LockMode::LOCK_WHILE_RUNNING,
        1500, 200, 5000
    )
    , YES_SETTLE_MS(
        "<b>Yes/No Settle (ms):</b><br>Wait after the arrow shows before Up, then A on Yes "
        "(the Starter Reset program waits 400).",
        LockMode::LOCK_WHILE_RUNNING,
        300, 0, 2000
    )
    , PRESS_GAP_MS(
        "<b>Time After Each Press (ms):</b><br>For the steps above.",
        LockMode::LOCK_WHILE_RUNNING,
        150, 50, 3000
    )
    , WINDOW_MARGIN_MS(
        "<b>Blink Margin (ms):</b><br>Keep the timed presses at least this far from a Starly "
        "blink. Targets whose gap is too short for the final presses are skipped.",
        LockMode::LOCK_WHILE_RUNNING,
        300, 0, 2000
    )
    , PRESS_LATENCY_MS(
        "<b>Press Latency (ms):</b><br>Press this much early to make up for the controller.",
        LockMode::LOCK_WHILE_RUNNING,
        50, 0, 500
    )
    , CHECK_SHINY(
        "<b>Check for Shiny:</b><br>After the final A, watch the battle start for shiny "
        "sparkles on your starter and log the result.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , DRY_RUN(
        "<b>Dry Run:</b><br>Re-find the advance, pick the target and log the plan, but press "
        "nothing.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , RESET_IF_NO_TARGET(
        "<b>Reset If No Target:</b><br>If this seed has no reachable shiny, reset the game "
        "and start again from the bedroom save. Needs Find Seed in Bedroom and Walk to Lake.",
        LockMode::LOCK_WHILE_RUNNING,
        true
    )
    , RESET_IF_NOT_SHINY(
        "<b>Reset If Not Shiny:</b><br>If the starter comes out not shiny, reset the game and "
        "start again from the bedroom save. Leave this off until Final A Offset is right, so "
        "you can check the starter's stats.",
        LockMode::LOCK_WHILE_RUNNING,
        false
    )
    , COLLECTION_DISPLAY()
    , STATE_DISPLAY()
    , TARGET_DISPLAY()
{
    PA_ADD_STATIC(m_start_here);

    PA_ADD_STATIC(m_section_bedroom);
    PA_ADD_OPTION(FIND_SEED_IN_BEDROOM);
    PA_ADD_OPTION(PLAYER_MODEL);
    PA_ADD_OPTION(BEDROOM_EYE_SOURCE);
    PA_ADD_OPTION(BEDROOM_EYE_X);
    PA_ADD_OPTION(BEDROOM_EYE_Y);
    PA_ADD_OPTION(BEDROOM_EYE_WIDTH);
    PA_ADD_OPTION(BEDROOM_EYE_HEIGHT);
    PA_ADD_OPTION(WALK_TO_LAKE);
    PA_ADD_OPTION(READ_TEXT_BOXES);
    PA_ADD_OPTION(WAIT_FOR_YOU_SECONDS);

    PA_ADD_STATIC(m_section_watch);
    PA_ADD_OPTION(SEED0);
    PA_ADD_OPTION(SEED1);
    PA_ADD_OPTION(SEARCH_MIN);
    PA_ADD_OPTION(SEARCH_MAX);
    PA_ADD_OPTION(ADVANCES_PER_TICK);
    PA_ADD_OPTION(EYE_SOURCE);
    PA_ADD_OPTION(EYE_X);
    PA_ADD_OPTION(EYE_Y);
    PA_ADD_OPTION(EYE_WIDTH);
    PA_ADD_OPTION(EYE_HEIGHT);

    PA_ADD_STATIC(m_section_pokemon);
    PA_ADD_OPTION(STARTER);
    PA_ADD_OPTION(TID);
    PA_ADD_OPTION(SID);

    PA_ADD_STATIC(m_section_filter);
    PA_ADD_OPTION(SHINY_WANTED);
    PA_ADD_OPTION(MIN_IV);
    PA_ADD_OPTION(NATURE_WANTED);
    PA_ADD_OPTION(MAX_WAIT_MINUTES);

    PA_ADD_STATIC(m_section_timeline);
    PA_ADD_OPTION(TIMELINE_LEAD);
    PA_ADD_OPTION(FINAL_OFFSET);
    PA_ADD_OPTION(STARLY_ADVANCES);
    PA_ADD_OPTION(BRIEFCASE_ADVANCES);
    PA_ADD_OPTION(BRIEFCASE_AFTER_BLINKS);
    PA_ADD_OPTION(POKEMON_NPCS);

    PA_ADD_STATIC(m_section_presses);
    PA_ADD_OPTION(TIMELINE_PRESS_DELAY_MS);
    PA_ADD_OPTION(SCRIPT_AFTER_STARLY);
    PA_ADD_OPTION(BRIEFCASE_PRESS_DELAY_MS);
    PA_ADD_OPTION(BRIEFCASE_OPEN_MS);
    PA_ADD_OPTION(YES_PROMPT_TIMEOUT_MS);
    PA_ADD_OPTION(YES_SETTLE_MS);
    PA_ADD_OPTION(PRESS_GAP_MS);
    PA_ADD_OPTION(WINDOW_MARGIN_MS);
    PA_ADD_OPTION(PRESS_LATENCY_MS);
    PA_ADD_OPTION(CHECK_SHINY);
    PA_ADD_OPTION(DRY_RUN);
    PA_ADD_OPTION(RESET_IF_NO_TARGET);
    PA_ADD_OPTION(RESET_IF_NOT_SHINY);

    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(TARGET_DISPLAY);

    EYE_X.add_listener(*this);
    EYE_Y.add_listener(*this);
    EYE_WIDTH.add_listener(*this);
    EYE_HEIGHT.add_listener(*this);
    FIND_SEED_IN_BEDROOM.add_listener(*this);
    BEDROOM_EYE_X.add_listener(*this);
    BEDROOM_EYE_Y.add_listener(*this);
    BEDROOM_EYE_WIDTH.add_listener(*this);
    BEDROOM_EYE_HEIGHT.add_listener(*this);
    update_eye_preview();
}
StarterRng::~StarterRng(){
    BEDROOM_EYE_HEIGHT.remove_listener(*this);
    BEDROOM_EYE_WIDTH.remove_listener(*this);
    BEDROOM_EYE_Y.remove_listener(*this);
    BEDROOM_EYE_X.remove_listener(*this);
    FIND_SEED_IN_BEDROOM.remove_listener(*this);
    EYE_HEIGHT.remove_listener(*this);
    EYE_WIDTH.remove_listener(*this);
    EYE_Y.remove_listener(*this);
    EYE_X.remove_listener(*this);
    LockGuard<Mutex> lg(m_preview_lock);
    m_bedroom_preview.reset();
    m_eye_preview.reset();
}
ImageFloatBox StarterRng::bedroom_eye_box() const{
    return ImageFloatBox(
        (double)(uint16_t)BEDROOM_EYE_X / 1920.0, (double)(uint16_t)BEDROOM_EYE_Y / 1080.0,
        (double)(uint16_t)BEDROOM_EYE_WIDTH / 1920.0, (double)(uint16_t)BEDROOM_EYE_HEIGHT / 1080.0
    );
}
ImageFloatBox StarterRng::eye_box() const{
    return ImageFloatBox(
        (double)(uint16_t)EYE_X / 1920.0, (double)(uint16_t)EYE_Y / 1080.0,
        (double)(uint16_t)EYE_WIDTH / 1920.0, (double)(uint16_t)EYE_HEIGHT / 1080.0
    );
}
void StarterRng::update_eye_preview(){
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
    m_eye_preview = std::make_unique<OverlayBoxScope>(m_system.overlay(), COLOR_RED, eye_box(), "Barry Eye Box");
    m_bedroom_preview.reset();
    if (FIND_SEED_IN_BEDROOM){
        m_bedroom_preview = std::make_unique<OverlayBoxScope>(
            m_system.overlay(), COLOR_YELLOW, bedroom_eye_box(), "Bedroom Eye Box"
        );
    }
}
void StarterRng::on_config_value_changed(void*){
    update_eye_preview();
}



static uint64_t starter_parse_seed(Logger& logger, const std::string& label, std::string text){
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


//  Watch Barry's eye until his blinks pin down a single position after the
//  bedroom seed, with "npcs" advances to every tick.
static BlinkRecovery starter_reidentify(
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

    WallClock deadline = current_time() + STARTER_REIDENTIFY_TIMEOUT;

    double estimated_threshold = -1;
    size_t estimated_from = 0;
    size_t last_count = 0;
    size_t failures = 0;

    while (true){
        if (current_time() > deadline){
            ret.failure_reason = "the advance was not re-found in "
                + std::to_string(STARTER_REIDENTIFY_TIMEOUT.count() / 60) + " minutes";
            return ret;
        }
        subcontext.wait_until(current_time() + config.poll_interval);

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
        display.set_progress(stream.size(), STARTER_REIDENTIFY_MIN_BLINKS);

        if (stream.size() == last_count || stream.size() < STARTER_REIDENTIFY_MIN_BLINKS){
            continue;
        }
        last_count = stream.size();

        TickFit fit = fit_tick_period(stream);
        double period = fit.period_seconds > 0 ? fit.period_seconds : STARTER_MEASURED_TICK_SECONDS;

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
            if (failures >= STARTER_FAILURES_BEFORE_TRIM){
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



//
//  The Project_Xs timeline, step for step (player_blink_gui.py, reidentifying_work):
//
//  Project_Xs counts "advances" from the reidentified position, two a tick. When
//  its timeline countdown ends it stops on a tick, still showing the count from
//  the tick before (N); that is when the timeline A is pressed. It then draws once
//  without counting it, adds advance_delay (the Starly arriving), and draws one
//  3-12 s blink interval for each Starly, also uncounted. From then on every Starly
//  blink is one counted advance whose roll sets that Starly's next interval, and
//  on the blink after the countdown of 10 it adds advance_delay_2 (the briefcase
//  opening) before drawing.
//
//  The A that opens the briefcase falls between the 10th and the 11th blink, and
//  the final A right after the blink that shows the target minus the offset.
//  The offset is found by trial, so as long as the program counts exactly like
//  Project_Xs, Papa Jefe's numbers carry over.
//
struct TimelineEvent{
    double seconds;     //  After the tick of the timeline A.
    uint64_t advance;   //  Project_Xs's count once this blink has happened.
};

struct TimelineConfig{
    uint16_t starly_advances = 41;
    uint16_t briefcase_advances = 48;
    uint8_t briefcase_after = 10;
    uint8_t pokemon = 2;
};

static std::vector<TimelineEvent> simulate_timeline(
    const Xorshift128State& base_state, uint64_t timeline_advance,
    const TimelineConfig& config, uint64_t stop_after_advance, size_t min_events
){
    Xorshift128 rng(base_state);
    rng.advance(timeline_advance);
    rng.next();                             //  drawn, not counted
    rng.advance(config.starly_advances);
    uint64_t advance = timeline_advance + config.starly_advances;

    using Entry = double;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
    for (uint8_t c = 0; c < config.pokemon; c++){
        queue.push(bdsp_pokemon_blink_interval(rng.next()));   //  drawn, not counted
    }

    std::vector<TimelineEvent> events;
    int countdown = config.briefcase_after;
    while (!queue.empty()){
        advance++;
        double when = queue.top();
        queue.pop();
        if (countdown > 0){
            countdown--;
        }else if (countdown != -1){
            countdown--;
            advance += config.briefcase_advances;
            rng.advance(config.briefcase_advances);
        }
        queue.push(when + bdsp_pokemon_blink_interval(rng.next()));
        events.push_back({when, advance});
        if (advance > stop_after_advance && events.size() >= min_events){
            break;
        }
        if (events.size() > 100000){
            break;
        }
    }
    return events;
}


struct StarterPlan{
    bool ok = false;
    std::string why_not;
    uint64_t target = 0;
    uint64_t timeline_advance = 0;      //  N: the count shown when the timeline A goes in
    uint64_t press_advance = 0;
    BdspPokemonResult result;
    double briefcase_seconds = 0;       //  after the timeline tick
    double final_seconds = 0;
    double final_window = 0;            //  gap between the two blinks around the final presses
    size_t final_event = 0;             //  1-based Starly blink the final presses follow
};

struct StarterTiming{
    TimelineConfig timeline;
    uint16_t lead = 200;
    int64_t offset = 63;
    uint8_t npcs = 2;
    double press_delay = 0.3;
    double after_starly = 0;            //  seconds the "after the timeline A" script takes
    double briefcase_delay = 0.25;
    double briefcase_ready = 0;         //  briefcase open + moving to the starter
    double final_seconds = 0;           //  the final presses
    double margin = 0.3;
};

static StarterPlan plan_for_target(
    const Xorshift128State& base_state, uint64_t anchor_advance,
    uint64_t target, const StarterTiming& timing
){
    StarterPlan plan;
    plan.target = target;

    if ((int64_t)target - timing.offset < 0 || target < timing.lead){
        plan.why_not = "too early";
        return plan;
    }
    plan.press_advance = (uint64_t)((int64_t)target - timing.offset);

    //  The timeline A can only go in on a tick, and Project_Xs's count only lands on
    //  every "npcs"-th advance from the anchor.
    uint64_t n = target - timing.lead;
    if (n < anchor_advance){
        plan.why_not = "before the re-found advance";
        return plan;
    }
    n -= (n - anchor_advance) % timing.npcs;
    plan.timeline_advance = n;

    std::vector<TimelineEvent> events = simulate_timeline(
        base_state, n, timing.timeline, plan.press_advance, timing.timeline.briefcase_after + 2
    );
    size_t b = timing.timeline.briefcase_after;
    if (events.size() < b + 1){
        plan.why_not = "timeline too short";
        return plan;
    }

    //  The briefcase A, between the countdown's last blink and the next.
    double briefcase_at = events[b - 1].seconds + timing.briefcase_delay;
    if (briefcase_at + timing.margin > events[b].seconds){
        plan.why_not = "the briefcase A would land too close to a Starly blink";
        return plan;
    }
    double first_presses_done = timing.press_delay + timing.after_starly;
    if (first_presses_done + timing.margin > briefcase_at){
        plan.why_not = "the text box after the Starly is not done before the briefcase";
        return plan;
    }
    plan.briefcase_seconds = briefcase_at;

    //  The blink that brings the count to the press advance.
    size_t index = events.size();
    for (size_t c = b; c < events.size(); c++){
        if (events[c].advance == plan.press_advance){
            index = c;
            break;
        }
        if (events[c].advance > plan.press_advance){
            break;
        }
    }
    if (index + 1 >= events.size()){
        plan.why_not = "the count skips the press advance";
        return plan;
    }

    double start = events[index].seconds + timing.margin;
    double window = events[index + 1].seconds - events[index].seconds;
    if (start + timing.final_seconds + timing.margin > events[index + 1].seconds){
        plan.why_not = "the gap between Starly blinks (" + tostr_fixed(window, 2)
            + "s) is too short for the final presses";
        return plan;
    }
    if (start < briefcase_at + timing.briefcase_ready){
        plan.why_not = "the briefcase would not be open in time";
        return plan;
    }

    plan.final_seconds = start;
    plan.final_window = window;
    plan.final_event = index + 1;
    plan.ok = true;
    return plan;
}



static WallClock add_seconds(WallClock time, double seconds){
    return time + std::chrono::duration_cast<WallDuration>(std::chrono::duration<double>(seconds));
}
static double seconds_until(WallClock time){
    return std::chrono::duration<double>(time - current_time()).count();
}



//
//  Text boxes
//
//  ShortDialogDetector finds the white box at the bottom of the screen. Its
//  text is dark grey on white, so it is turned black and white and read with
//  OCR. Only letters are kept, lower case, so "Professor!" reads "professor".
//

const ImageFloatBox STARTER_DIALOG_TEXT(0.215, 0.835, 0.565, 0.125);
const ImageFloatBox STARTER_YES_NO_ARROW(0.50, 0.60, 0.35, 0.20);   //  as the Starter Reset program

//  True if "text" contains any of the "|"-separated parts of "wanted".
static bool text_matches(const std::string& text, const std::string& wanted){
    size_t start = 0;
    while (start <= wanted.size()){
        size_t end = wanted.find('|', start);
        if (end == std::string::npos){
            end = wanted.size();
        }
        std::string part = wanted.substr(start, end - start);
        if (!part.empty() && text.find(part) != std::string::npos){
            return true;
        }
        start = end + 1;
    }
    return false;
}

static std::string letters_only(const std::string& text){
    std::string ret;
    for (char ch : text){
        if (std::isalpha((unsigned char)ch)){
            ret += (char)std::tolower((unsigned char)ch);
        }
    }
    return ret;
}

//  The white strips just inside the box's left and right edges. The game's
//  ShortDialogDetector also wants detail outside the box, which a plain lake
//  background doesn't have, so only the white strips are checked here.
const ImageFloatBox STARTER_DIALOG_LEFT_WHITE(0.21, 0.835, 0.008, 0.12);
const ImageFloatBox STARTER_DIALOG_RIGHT_WHITE(0.785, 0.835, 0.008, 0.12);

//  False if no text box is on screen. "text" is the box's letters.
static bool read_text_box(SingleSwitchProgramEnvironment& env, std::string& text, VideoSnapshot* keep = nullptr){
    text.clear();
    VideoSnapshot snapshot = env.console.video().snapshot();
    if (!snapshot){
        return false;
    }
    if (keep != nullptr){
        *keep = snapshot;
    }
    ShortDialogDetector detector;
    bool box = detector.detect(*snapshot.frame);
    if (!box){
        box = is_white(extract_box_reference(*snapshot.frame, STARTER_DIALOG_LEFT_WHITE))
            && is_white(extract_box_reference(*snapshot.frame, STARTER_DIALOG_RIGHT_WHITE));
    }
    if (!box){
        return false;
    }
    ImageViewRGB32 area = extract_box_reference(*snapshot.frame, STARTER_DIALOG_TEXT);
    //  Up to 0x60c0a0 keeps the dark grey text and the green names ("Turtwig").
    ImageRGB32 filtered = to_blackwhite_rgb32_range(area, true, 0xff000000, 0xff60c0a0);
    text = letters_only(OCR::ocr_read(Language::English, filtered, OCR::PageSegMode::SINGLE_BLOCK));
    return true;
}

//  Press A through text boxes. A box is pressed once its text has stopped
//  printing: the same read twice in a row, or text on screen for 1.5 s even if
//  OCR reads it a little differently each time. With "stop_at" set, stop
//  without pressing on the first box whose text contains it; otherwise stop
//  once no box has shown for "quiet" after the last one (or for "first_wait"
//  if none showed at all). "limit" counts from the last A press, so a long run
//  of boxes is fine as long as each one moves on.
static bool talk_through(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const std::string& label, const char* stop_at,
    std::chrono::milliseconds first_wait, std::chrono::milliseconds quiet,
    std::chrono::seconds limit, WallClock deadline = WallClock::max(),
    const char* skip = nullptr      //  never press a box matching this (the one just pressed)
){
    WallClock start = current_time();
    WallClock last_box = start;
    WallClock last_progress = start;
    WallClock text_since = WallClock::max();
    bool any = false;
    std::string previous;
    std::string logged;
    std::string pressed;
    WallClock pressed_at = start - std::chrono::seconds(60);   //  not WallClock::min(): "now - min" overflows
    size_t presses = 0;
    VideoSnapshot last_frame;

    while (current_time() < last_progress + limit && current_time() < deadline){
        std::string text;
        bool box = read_text_box(env, text, &last_frame);
        WallClock now = current_time();
        if (box){
            any = true;
            last_box = now;
            if (text != logged){
                env.log(label + ": read \"" + text + "\"");
                logged = text;
            }
            if (stop_at != nullptr && text.size() >= 4 && text_matches(text, stop_at)
                && (text == previous || now - text_since > 600ms)
            ){
                env.log(label + ": reached \"" + text + "\" after " + std::to_string(presses)
                    + " A presses.", COLOR_BLUE);
                return true;
            }
            if (text_since == WallClock::max()){
                text_since = now;
            }
            //  A box of only "..." has no letters, so it goes on time alone.
            bool settled = (text.size() >= 4 && text == previous)
                || now - text_since > 1500ms;
            //  The box after an A can take a moment to change; only press the
            //  same text again if it has stayed for a while.
            bool fresh = text != pressed || now - pressed_at > 2500ms;
            if (skip != nullptr && text.size() >= 4 && text_matches(text, skip)){
                fresh = false;
            }
            if (settled && fresh && now - pressed_at > 1200ms){
                env.log(label + ": \"" + text + "\" -> A");
                pbf_press_button(context, BUTTON_A, 80ms, 0ms);
                context.wait_for_all_requests();
                pressed = text;
                pressed_at = current_time();
                last_progress = pressed_at;
                text_since = WallClock::max();
                presses++;
                previous.clear();
                context.wait_for(400ms);
                continue;
            }
            previous = text;
        }else{
            if (!logged.empty() || previous.size() > 0){
                env.log(label + ": no text box.");
            }
            logged.clear();
            previous.clear();
            text_since = WallClock::max();
            if (stop_at == nullptr){
                if (any && now - last_box > quiet){
                    env.log(label + ": no more text boxes after " + std::to_string(presses)
                        + " A presses.", COLOR_BLUE);
                    return true;
                }
                if (!any && now - start > first_wait){
                    env.log(label + ": no text box showed.", COLOR_ORANGE);
                    return true;
                }
            }
        }
        context.wait_for(250ms);
    }
    if (last_frame){
        std::string path = "StarterRng-TextBox-" + now_to_filestring() + ".png";
        if (last_frame.frame->save(path)){
            env.log(label + ": saved the last frame as " + path, COLOR_ORANGE);
        }
    }
    return false;
}

void StarterRng::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  Resetting needs the whole run automated from the bedroom save.
    bool can_reset = FIND_SEED_IN_BEDROOM && WALK_TO_LAKE && !DRY_RUN;
    for (size_t attempt = 1;; attempt++){
        env.log("Starter RNG attempt " + std::to_string(attempt) + ".", COLOR_BLUE);
        Outcome outcome = run_once(env, context);
        bool reset = can_reset && (
            (outcome == Outcome::NO_TARGET && RESET_IF_NO_TARGET) ||
            (outcome == Outcome::NOT_SHINY && RESET_IF_NOT_SHINY)
        );
        if (!reset){
            if (outcome == Outcome::NO_TARGET){
                throw UserSetupError(env.logger(),
                    "No reachable shiny for this seed. Allow a longer wait or loosen the "
                    "filters, or turn on Reset If No Target, then reset to the bedroom and "
                    "try again."
                );
            }
            return;
        }
        env.log("Resetting the game for a new seed.", COLOR_BLUE);
        go_home(env.console, context);
        if (!reset_game_from_home(
            env, env.console, context,
            ConsoleSettings::instance().TOLERATE_SYSTEM_UPDATE_MENU_FAST
        )){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "Could not reset the game back to the bedroom save.",
                env.console
            );
        }
        context.wait_for_all_requests();
    }
}

StarterRng::Outcome StarterRng::run_once(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    COLLECTION_DISPLAY.reset();
    STATE_DISPLAY.reset();
    TARGET_DISPLAY.reset();

    //  Read every setting up front so a bad one fails before any watching starts.
    bool find_here = FIND_SEED_IN_BEDROOM;
    Xorshift128State base_state;
    if (!find_here){
        uint64_t seed0 = starter_parse_seed(env.logger(), "Seed 0", SEED0);
        uint64_t seed1 = starter_parse_seed(env.logger(), "Seed 1", SEED1);
        base_state = xorshift128_state_from_seed_pair(seed0, seed1);
        env.log("Bedroom state: " + base_state.to_string(), COLOR_BLUE);
    }
    bool walk = find_here && WALK_TO_LAKE;
    Script walk_to_lake;
    if (walk){
        walk_to_lake = parse_script(
            env.logger(), "Bedroom to Lake Verity", STARTER_BEDROOM_TO_LAKE_ROUTE, STARTER_ROUTE_GAP
        );
    }

    uint64_t search_min = (uint64_t)SEARCH_MIN;
    uint64_t search_max = (uint64_t)SEARCH_MAX;
    if (search_max <= search_min){
        throw UserSetupError(env.logger(), "Search Up To must be more than Search From.");
    }
    uint8_t npcs = (uint8_t)ADVANCES_PER_TICK;

    Milliseconds gap((uint16_t)PRESS_GAP_MS);
    Script after_starly = parse_script(env.logger(), "After the Timeline A", SCRIPT_AFTER_STARLY, gap);
    double yes_timeout = (double)(uint16_t)YES_PROMPT_TIMEOUT_MS / 1000.0;
    double yes_settle = (double)(uint16_t)YES_SETTLE_MS / 1000.0;

    Starter starter = STARTER;
    size_t rights = starter == Starter::TURTWIG ? 0 : starter == Starter::CHIMCHAR ? 1 : 2;
    const char* starter_name = starter == Starter::TURTWIG ? "Turtwig"
        : starter == Starter::CHIMCHAR ? "Chimchar" : "Piplup";

    BdspStaticTemplate tmpl;
    tmpl.species = starter_name;
    tmpl.level = STARTER_LEVEL;
    tmpl.guaranteed_ivs = 0;
    tmpl.ability_kind = 3;
    tmpl.gender_ratio = STARTER_GENDER_RATIO;
    tmpl.shiny_locked = false;
    tmpl.roamer = false;
    uint16_t tsv = (uint16_t)(((uint16_t)TID ^ (uint16_t)SID) >> 4);

    ShinyWanted shiny_wanted = SHINY_WANTED;
    uint8_t min_iv = (uint8_t)MIN_IV;
    size_t nature_wanted = NATURE_WANTED.current_value();
    auto accept = [&](const BdspPokemonResult& result){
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
        if (nature_wanted != STARTER_NATURE_NONE && result.nature != nature_wanted){
            return false;
        }
        return true;
    };

    StarterTiming timing;
    timing.timeline.starly_advances = (uint16_t)STARLY_ADVANCES;
    timing.timeline.briefcase_advances = (uint16_t)BRIEFCASE_ADVANCES;
    timing.timeline.briefcase_after = (uint8_t)BRIEFCASE_AFTER_BLINKS;
    timing.timeline.pokemon = (uint8_t)POKEMON_NPCS;
    timing.lead = (uint16_t)TIMELINE_LEAD;
    timing.offset = (int64_t)FINAL_OFFSET;
    timing.npcs = npcs;
    timing.press_delay = (double)(uint16_t)TIMELINE_PRESS_DELAY_MS / 1000.0;
    timing.after_starly = after_starly.seconds();
    timing.briefcase_delay = (double)(uint16_t)BRIEFCASE_PRESS_DELAY_MS / 1000.0;
    timing.briefcase_ready = (double)(uint16_t)BRIEFCASE_OPEN_MS / 1000.0
        + (double)rights * std::chrono::duration<double>(BRIEFCASE_RIGHT_HOLD + BRIEFCASE_RIGHT_GAP).count();
    //  A, the wait for Yes/No (at most), the settle, Up, A, plus a read of the box.
    timing.final_seconds = 0.08 + yes_timeout + 0.3 + yes_settle + 0.08 + 0.25 + 0.08;
    timing.margin = (double)(uint16_t)WINDOW_MARGIN_MS / 1000.0;
    double latency = (double)(uint16_t)PRESS_LATENCY_MS / 1000.0;

    if ((int64_t)timing.lead <= timing.offset + (int64_t)timing.timeline.starly_advances
        + (int64_t)timing.timeline.briefcase_after + 1 + (int64_t)timing.timeline.briefcase_advances
    ){
        throw UserSetupError(env.logger(),
            "Timeline Lead is too small: the final A would come before the briefcase opens. "
            "Raise Timeline Lead or lower Final A Offset."
        );
    }


    //  0. The seed, from the player's blinks in the bedroom.
    if (find_here){
        env.log("Finding the seed from your blinks in the bedroom. Keep the Switch text box "
            "open and leave the controller alone. The first 3 minutes learn what a blink "
            "looks like.");
        BlinkRecoveryConfig bedroom;
        bedroom.npcs = 1;
        //  No keep-awake presses: nothing is pressed while the seed is found. (An
        //  empty nudge would flick the camera stick, so it is a no-op instead.)
        bedroom.keep_awake_interval = std::chrono::seconds(24 * 3600);
        bedroom.nudge = [](ProControllerContext&){};
        Script open_box = parse_script(
            env.logger(), "Open the Switch Text Box", STARTER_OPEN_BOX_ROUTE, STARTER_ROUTE_GAP
        );
        run_script(env, context, "Open the Switch text box", open_box);
        context.wait_for_all_requests();
        BlinkRecovery found = find_seed_from_eye(
            env, context, bedroom_eye_box(), PLAYER_MODEL.model_number(),
            BEDROOM_EYE_SOURCE == EyeSource::CAPTURE, bedroom, COLLECTION_DISPLAY
        );
        if (!found.success){
            throw UserSetupError(env.logger(),
                "Gave up on the bedroom seed: " + found.failure_reason + ". Check the yellow box "
                "is on your character's eye and that you are talking to the Switch."
            );
        }
        base_state = found.state;
        uint64_t seed0 = 0;
        uint64_t seed1 = 0;
        xorshift128_state_to_seed_pair(base_state, seed0, seed1);
        uint64_t bedroom_advance = found.clock.advance_at(current_time());
        STATE_DISPLAY.set_state(base_state, bedroom_advance);
        STATE_DISPLAY.set_confidence_unique();
        env.log("Bedroom seed found. Seed 0: " + tostr_hex_padded(16, seed0)
            + ", Seed 1: " + tostr_hex_padded(16, seed1) + ", now at advance "
            + std::to_string(bedroom_advance) + ".", COLOR_BLUE);

        //  Walking can only add advances, so the lake search starts here.
        search_min = bedroom_advance;
        search_max = bedroom_advance + (uint64_t)SEARCH_MAX;
        COLLECTION_DISPLAY.reset();

        if (walk && READ_TEXT_BOXES){
            env.log("Walking to Lake Verity, reading the text boxes.");
            run_script(env, context, "Bedroom to the stairs and Mom",
                parse_script(env.logger(), "Walk 1", STARTER_WALK_TO_MOM, STARTER_ROUTE_GAP));
            context.wait_for_all_requests();
            talk_through(env, context, "Mom", nullptr, 8000ms, 4000ms, std::chrono::seconds(120));
            run_script(env, context, "To Lake Verity",
                parse_script(env.logger(), "Walk 2", STARTER_WALK_TO_LAKE, STARTER_ROUTE_GAP));
            context.wait_for_all_requests();
            if (!talk_through(env, context, "Lake cutscene", STARTER_BARRY_LINE,
                0ms, 0ms, std::chrono::seconds(240)
            )){
                OperationFailedExceptionWithScreenshot::fire(
                    ErrorReportMode::NO_ERROR_REPORT,
                    "Did not reach Barry's \"What was that about those two?\" within 4 minutes.",
                    env.console
                );
            }
        }else if (walk){
            env.log("Walking to Lake Verity: " + std::to_string(walk_to_lake.steps.size())
                + " steps, about " + tostr_fixed(walk_to_lake.seconds(), 0) + "s.");
            run_script(env, context, "Bedroom to Lake Verity", walk_to_lake);
            context.wait_for_all_requests();
            pbf_wait(context, 1000ms);
            context.wait_for_all_requests();
        }else{
            env.log("Seed found. Play to Lake Verity yourself now (do not save) and stop on "
                "Barry's \"What was that about those two?\". Watching starts in "
                + std::to_string((uint16_t)WAIT_FOR_YOU_SECONDS) + " seconds.", COLOR_BLUE);
            pbf_wait(context, std::chrono::seconds((uint16_t)WAIT_FOR_YOU_SECONDS));
            context.wait_for_all_requests();
        }
    }


    //  1. Watch Barry's eye.
    ImageFloatBox box = eye_box();
    std::vector<BdspEyeTemplate> setups = lake_eye_templates(1);
    BdspEyeTemplate barry = setups[1];
    barry.box = box;
    barry.label = "Barry";
    setups = {barry};
    std::vector<ImageRGB32> eyes;
    if (EYE_SOURCE == EyeSource::CAPTURE){
        env.log("Capturing Barry's eye from the screen. Keep the cutscene paused on his line.");
        eyes.emplace_back(capture_open_eye(env, context, box));
    }else{
        eyes = load_eye_templates(setups);
    }
    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;
    make_blink_watchers(setups, eyes, watchers, callbacks);

    BlinkRecoveryConfig config;
    config.npcs = npcs;
    //  Nothing may be pressed in the cutscene except the timeline presses.
    config.keep_awake_interval = std::chrono::seconds(24 * 3600);
    config.nudge = [](ProControllerContext&){};
    //  After the text box moves on, Barry may turn away. Keep going on the clock.
    config.max_reanchor_failures = 1000000;


    //  2. Re-find the advance.
    env.log("Re-finding the advance from Barry's blinks (" + std::to_string(npcs)
        + " advances a tick, searching " + std::to_string(search_min) + " to "
        + std::to_string(search_max) + ").");
    BlinkRecovery recovery = starter_reidentify(
        env, context, watchers, callbacks, COLLECTION_DISPLAY, config,
        base_state, search_min, search_max, npcs
    );
    if (!recovery.success){
        throw UserSetupError(env.logger(),
            "Gave up: " + recovery.failure_reason + ". Check the red box is on Barry's eye, "
            "the seeds are from this session's bedroom, and Search Up To is high enough."
        );
    }
    uint64_t now_advance = recovery.clock.advance_at(current_time());
    STATE_DISPLAY.set_state(recovery.state, now_advance);
    STATE_DISPLAY.set_confidence_unique();
    env.log("Re-found: advance " + std::to_string(recovery.clock.anchor_advance)
        + " at Barry's last blink, now about " + std::to_string(now_advance)
        + ", tick " + tostr_fixed(recovery.clock.tick_seconds, 4) + "s.", COLOR_BLUE);


    //  3. Pick the nearest target the timeline can reach.
    double seconds_per_advance = recovery.clock.tick_seconds / (double)npcs;
    uint64_t min_timeline = now_advance
        + (uint64_t)std::ceil((STARTER_MIN_SECONDS_TO_TIMELINE + 5.0) / seconds_per_advance);
    uint64_t from = min_timeline + timing.lead;
    uint64_t to = from + (uint64_t)((double)(uint16_t)MAX_WAIT_MINUTES * 60.0 / seconds_per_advance);

    BdspStaticSearcher searcher(base_state, tmpl, tsv, BDSP_NO_SYNCHRONIZE);
    env.log("Searching targets " + std::to_string(from) + " to " + std::to_string(to) + ".");
    StarterPlan plan;
    size_t candidates = 0;
    while (from <= to && candidates < STARTER_MAX_CANDIDATES){
        std::vector<BdspRngHit> hits = searcher.scan(from, to, accept, true, &context);
        if (hits.empty()){
            break;
        }
        candidates++;
        StarterPlan candidate = plan_for_target(
            base_state, recovery.clock.anchor_advance, hits[0].advances, timing
        );
        candidate.result = hits[0].result;
        if (candidate.ok){
            plan = candidate;
            break;
        }
        env.log("Skipping advance " + std::to_string(hits[0].advances) + ": " + candidate.why_not + ".");
        from = hits[0].advances + 1;
    }
    if (!plan.ok){
        TARGET_DISPLAY.set_note("Nothing reachable within the wait limit.");
        env.log("No reachable advance up to " + std::to_string(to) + " gives what you asked for.",
            COLOR_ORANGE);
        return Outcome::NO_TARGET;
    }
    TARGET_DISPLAY.set_target(plan.result, plan.target);
    TARGET_DISPLAY.set_correction(timing.offset);

    WallClock tick = recovery.clock.time_of_advance(plan.timeline_advance + npcs);
    env.log("Target advance " + std::to_string(plan.target) + ": " + plan.result.to_string(), COLOR_BLUE);
    env.log("Plan (Project_Xs count): timeline A at " + std::to_string(plan.timeline_advance)
        + " in about " + tostr_fixed(seconds_until(tick), 0) + "s; briefcase A "
        + tostr_fixed(plan.briefcase_seconds, 1) + "s later; final presses after Starly blink "
        + std::to_string(plan.final_event) + " at " + std::to_string(plan.press_advance)
        + " (target - " + std::to_string(timing.offset) + "), "
        + tostr_fixed(plan.final_seconds, 1) + "s after the timeline A, in a "
        + tostr_fixed(plan.final_window, 2) + "s gap.", COLOR_BLUE);

    if (DRY_RUN){
        env.log("Dry run: stopping before any press.", COLOR_BLUE);
        return Outcome::FINISHED;
    }


    //  4. Keep re-anchoring on Barry's blinks until the timeline A is under
    //  200 s away, then go on to the "Professor" box. After that Barry's eye
    //  is out of shot and the advances are counted on the clock.
    if (seconds_until(recovery.clock.time_of_advance(plan.timeline_advance + npcs))
        > STARTER_PROFESSOR_LEAD_SECONDS
    ){
        env.log("Watching Barry's blinks until the timeline A is "
            + tostr_fixed(STARTER_PROFESSOR_LEAD_SECONDS, 0) + "s away.", COLOR_BLUE);
        hold_and_reanchor(
            env, context, watchers, callbacks, recovery, config,
            plan.timeline_advance + npcs, STARTER_PROFESSOR_LEAD_SECONDS, STATE_DISPLAY
        );
    }
    if (!talk_through(env, context, "To the Professor box", STARTER_PROFESSOR_LINE,
        0ms, 0ms, std::chrono::seconds(20)
    )){
        OperationFailedExceptionWithScreenshot::fire(
            ErrorReportMode::NO_ERROR_REPORT,
            "Could not read the \"I heard them say Professor\" text box, so the timeline A "
            "would land on the wrong box.",
            env.console
        );
    }

    //  From here on Barry's eye is out of shot, so the advances are counted
    //  from the clock fitted at the reidentify, with no more blink watching.
    tick = recovery.clock.time_of_advance(plan.timeline_advance + npcs);
    env.log("Counting advances on the clock: timeline A at count "
        + std::to_string(plan.timeline_advance) + " in "
        + tostr_fixed(seconds_until(tick), 1) + "s.", COLOR_BLUE);
    while (seconds_until(tick) > 30 + STARTER_HOLD_LEAD_SECONDS){
        context.wait_until(add_seconds(current_time(), 30.0));
        uint64_t clock_advance = recovery.clock.advance_at(current_time());
        env.log("Clock at advance " + std::to_string(clock_advance) + ", timeline A in "
            + tostr_fixed(seconds_until(tick), 0) + "s.");
    }
    WallClock timeline_press = add_seconds(tick, timing.press_delay - latency);
    if (current_time() > timeline_press){
        env.log("Running " + tostr_fixed(-seconds_until(timeline_press), 3)
            + "s late for the timeline A.", COLOR_ORANGE);
    }


    //  5. The timeline.
    context.wait_until(timeline_press);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    env.log("Timeline A pressed (count " + std::to_string(plan.timeline_advance) + ").", COLOR_BLUE);

    WallClock briefcase_press = add_seconds(tick, plan.briefcase_seconds - latency);
    if (READ_TEXT_BOXES){
        //  Through the boxes after the Starly ("..." and the rest) to "What's
        //  going on?", which the briefcase A closes.
        if (!talk_through(env, context, "After the timeline A", STARTER_BRIEFCASE_LINE,
            0ms, 0ms, std::chrono::seconds(30), add_seconds(briefcase_press, -0.3),
            STARTER_PROFESSOR_LINE
        )){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "The \"What's going on?\" box did not show before the briefcase A was due, "
                "so the briefcase would open late.",
                env.console
            );
        }
    }else{
        run_script(env, context, "After the timeline A", after_starly);
    }
    context.wait_for_all_requests();

    if (current_time() > briefcase_press){
        env.log("Running " + tostr_fixed(-seconds_until(briefcase_press), 3)
            + "s late for the briefcase A.", COLOR_ORANGE);
    }
    context.wait_until(briefcase_press);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    env.log("Briefcase A pressed.", COLOR_BLUE);

    if (READ_TEXT_BOXES){
        //  "Look! These are Poke Balls!..." and on to "Which one do you want, then?"
        context.wait_for(1000ms);
        if (!talk_through(env, context, "After the briefcase A", STARTER_CHOOSE_LINE,
            0ms, 0ms, std::chrono::seconds(20), WallClock::max(), STARTER_BRIEFCASE_LINE
        )){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "The \"Which one do you want, then?\" box did not show after the briefcase A.",
                env.console
            );
        }
        if (STARTER_A_ON_CHOOSE_BOX){
            pbf_press_button(context, BUTTON_A, 80ms, 1000ms);
        }else{
            context.wait_for(1000ms);   //  the cursor moves with this box still up
        }
    }else{
        context.wait_until(add_seconds(current_time(), (double)(uint16_t)BRIEFCASE_OPEN_MS / 1000.0));
    }
    for (size_t c = 0; c < rights; c++){
        pbf_press_dpad(context, DPAD_RIGHT, BRIEFCASE_RIGHT_HOLD, BRIEFCASE_RIGHT_GAP);
    }
    context.wait_for_all_requests();
    env.log(std::string("Cursor moved to ") + starter_name + ".");

    WallClock final_press = add_seconds(tick, plan.final_seconds - latency);
    env.log("Final presses in " + tostr_fixed(seconds_until(final_press), 0) + "s.");
    if (current_time() > final_press){
        env.log("Running " + tostr_fixed(-seconds_until(final_press), 3)
            + "s late for the final presses.", COLOR_ORANGE);
    }
    context.wait_until(final_press);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    {
        //  Wait for the Yes/No arrow, as the Starter Reset program does.
        SelectionArrowFinder arrow(env.console.overlay(), STARTER_YES_NO_ARROW, COLOR_RED);
        WallClock deadline = add_seconds(current_time(), yes_timeout);
        bool seen = false;
        while (current_time() < deadline){
            VideoSnapshot snapshot = env.console.video().snapshot();
            if (snapshot && arrow.detect(*snapshot.frame)){
                seen = true;
                break;
            }
            context.wait_for(30ms);
        }
        //  Read the box a few times inside the settle wait, keeping the first
        //  read that names a starter.
        std::string wanted = letters_only(starter_name);
        const char* names[] = {"turtwig", "chimchar", "piplup"};
        std::string text;
        std::string named;
        WallClock settle_end = add_seconds(current_time(), (double)(uint16_t)YES_SETTLE_MS / 1000.0);
        do{
            std::string read;
            if (read_text_box(env, read) && read.size() > text.size()){
                text = read;
            }
            for (const char* name : names){
                if (text.find(name) != std::string::npos){
                    named = name;
                }
            }
            if (!named.empty()){
                break;
            }
            context.wait_for(60ms);
        }while (current_time() < settle_end);

        if (named != wanted){
            pbf_press_button(context, BUTTON_B, 80ms, 0ms);
            context.wait_for_all_requests();
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "The Yes/No box reads \"" + text + "\", which does not name " + starter_name
                    + ". Pressed B instead of Yes.",
                env.console
            );
        }
        if (!seen){
            env.log("No Yes/No arrow seen; pressing Up and A anyway.", COLOR_ORANGE);
        }else{
            env.log("Yes/No box: \"" + text + "\".");
        }
        context.wait_until(settle_end);
    }
    pbf_press_dpad(context, DPAD_UP, 80ms, 250ms);
    pbf_press_button(context, BUTTON_A, 80ms, 0ms);
    context.wait_for_all_requests();
    env.log("Final presses done, aiming at advance " + std::to_string(plan.target) + ": "
        + plan.result.to_string(), COLOR_BLUE);


    //  6. Check the starter as the battle starts.
    if (CHECK_SHINY){
        pbf_wait(context, 5000ms);
        context.wait_for_all_requests();
        DoublesShinyDetection result_wild;
        ShinyDetectionResult result_own;
        detect_shiny_battle(
            env, env.console, context,
            result_wild, result_own,
            NOTIFICATION_ERROR_RECOVERABLE,
            YOUR_POKEMON,
            std::chrono::seconds(45),
            false
        );
        if (result_own.shiny_type == ShinyType::UNKNOWN){
            env.log("Could not tell whether the starter is shiny. Check it by hand.", COLOR_ORANGE);
        }else if (is_likely_shiny(result_own.shiny_type)){
            env.log(std::string("Shiny ") + starter_name + "! Finish the battle and save.", COLOR_BLUE);
            pbf_wait(context, 5000ms);
            pbf_press_button(context, BUTTON_CAPTURE, 2000ms, 2000ms);
            context.wait_for_all_requests();
            return Outcome::FINISHED;
        }else{
            env.log(std::string("Not shiny. Finish the battle, check the ") + starter_name
                + "'s nature and stats, find them in PokeFinder from the seeds to see which "
                "advance you got, and change Final A Offset by the difference. Then reset to "
                "the bedroom save.", COLOR_ORANGE);
            return Outcome::NOT_SHINY;
        }
    }else{
        env.log("Finish the battle and check the starter.");
    }
    return Outcome::FINISHED;
}



}
}
}
