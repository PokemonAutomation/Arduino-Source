/*  Mysterious Shard Farmer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstring>
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/Filesystem/Filesystem.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/Language.h"
#include "CommonTools/Images/ImageFilter.h"
#include "CommonTools/OCR/OCR_Routines.h"
#include "CommonFramework/Notifications/ProgramNotifications.h"
#include "CommonFramework/ProgramStats/StatsTracking.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlay.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "Pokemon/Pokemon_Strings.h"
#include "PokemonBDSP/Inference/PokemonBDSP_UndergroundTemplates.h"
#include "PokemonBDSP/Programs/PokemonBDSP_GameNavigation.h"
#include "CommonFramework/Exceptions/OperationFailedException.h"
#include "CommonFramework/Exceptions/OperationFailedExceptionWithScreenshot.h"
#include "CommonFramework/ImageTools/ImageStats.h"
#include "CommonTools/VisualDetectors/BlackScreenDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MenuDetector.h"
#include "PokemonBDSP/Programs/PokemonBDSP_RunFromBattle.h"
#include "PokemonBDSP_MysteriousShardFarmer.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;


MysteriousShardFarmer_Descriptor::MysteriousShardFarmer_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:MysteriousShardFarmer",
        STRING_POKEMON + " BDSP", "Mysterious Shard Farmer",
        "",
        "Dig in the Grand Underground until you have enough Mysterious Shards S and L "
        "for the Ramanas Park slates. English game language.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_RequiresPrecision,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::DISABLE_COMMANDS
    )
{}
struct MysteriousShardFarmer_Descriptor::Stats : public StatsTracker{
    Stats()
        : m_trips(m_stats["Trips"])
        , m_digs(m_stats["Digs"])
        , m_shard_s(m_stats["Shard S"])
        , m_shard_l(m_stats["Shard L"])
        , m_statues(m_stats["Statues"])
        , m_errors(m_stats["Errors"])
    {
        m_display_order.emplace_back("Trips");
        m_display_order.emplace_back("Digs");
        m_display_order.emplace_back("Shard S");
        m_display_order.emplace_back("Shard L");
        m_display_order.emplace_back("Statues", HIDDEN_IF_ZERO);
        m_display_order.emplace_back("Errors", HIDDEN_IF_ZERO);
    }
    std::atomic<uint64_t>& m_trips;
    std::atomic<uint64_t>& m_digs;
    std::atomic<uint64_t>& m_shard_s;
    std::atomic<uint64_t>& m_shard_l;
    std::atomic<uint64_t>& m_statues;
    std::atomic<uint64_t>& m_errors;
};
std::unique_ptr<StatsTracker> MysteriousShardFarmer_Descriptor::make_stats() const{
    return std::unique_ptr<StatsTracker>(new Stats());
}



MysteriousShardFarmer::MysteriousShardFarmer()
    : m_instructions(
        "Ramanas Park must be open, so the Underground has Mysterious Shards. "
        "Register the Explorer Kit on the + wheel (any slot), stand "
        "outside Ramanas Park, then start the program. The game must be in English."
    )
    , TARGET_POINTS(
        "<b>Target Slates:</b><br>Stop once this many slates can be made "
        "(1 Shard L or 3 Shard S each). All the slates need 16.",
        LockMode::LOCK_WHILE_RUNNING,
        16, 1, 1000
    )
    , MAP_MOVES(
        "<b>Map Moves:</b><br>On each trip, how many short walks to make toward the "
        "dig spots (yellow diamonds) on the minimap before going back up.",
        LockMode::LOCK_WHILE_RUNNING,
        200, 10, 2000
    )
    , SEARCH_STEPS(
        "<b>Search Length:</b><br>Only used if the minimap can't be read: how many R+A "
        "presses to make while walking diagonally up-left instead.",
        LockMode::LOCK_WHILE_RUNNING,
        50, 1, 1000
    )
    , MAX_TRIPS(
        "<b>Max Trips:</b><br>Stop after this many trips underground. Zero means no limit.",
        LockMode::LOCK_WHILE_RUNNING,
        0, 0, 100000
    )
    , m_items_text(
        "<b>Items to dig out:</b> Mysterious Shards come first when ticked. Items are told apart by "
        "colour before they're dug, so each box covers every item of that colour. Unticked finds are "
        "left in the wall."
    )
    , DIG_PINK("<b>Pink:</b> Mysterious Shard S and L", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_RED("<b>Red:</b> Red Sphere S and L", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_BLUE("<b>Blue:</b> Blue Sphere S and L", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_GREEN("<b>Green:</b> Green Sphere S and L, Green Shard, Moon Stone", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_WHITE("<b>White:</b> Pale Sphere, Prism Sphere L, Heart Scale, Everstone", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_CYAN("<b>Light blue:</b> Prism Sphere S, Blue Shard", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_VIOLET("<b>Violet:</b> Water Stone", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_GOLD("<b>Yellow and gold:</b> Revive, stone boxes (statues)", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_SALMON("<b>Salmon:</b> Red Shard, Star Piece", LockMode::LOCK_WHILE_RUNNING, true)
    , DIG_OTHER(
        "<b>Anything else:</b> items whose colour isn't clear: other stones, plates, fossils, Hard Stone",
        LockMode::LOCK_WHILE_RUNNING, true
    )
    , NOTIFICATION_STATUS_UPDATE("Status Update", true, false, std::chrono::seconds(3600))
    , NOTIFICATIONS({
        &NOTIFICATION_STATUS_UPDATE,
        &NOTIFICATION_PROGRAM_FINISH,
        &NOTIFICATION_ERROR_FATAL,
    })
{
    PA_ADD_STATIC(m_instructions);
    PA_ADD_OPTION(TARGET_POINTS);
    PA_ADD_OPTION(MAP_MOVES);
    PA_ADD_OPTION(SEARCH_STEPS);
    PA_ADD_OPTION(MAX_TRIPS);
    PA_ADD_STATIC(m_items_text);
    PA_ADD_OPTION(DIG_PINK);
    PA_ADD_OPTION(DIG_RED);
    PA_ADD_OPTION(DIG_BLUE);
    PA_ADD_OPTION(DIG_GREEN);
    PA_ADD_OPTION(DIG_WHITE);
    PA_ADD_OPTION(DIG_CYAN);
    PA_ADD_OPTION(DIG_VIOLET);
    PA_ADD_OPTION(DIG_GOLD);
    PA_ADD_OPTION(DIG_SALMON);
    PA_ADD_OPTION(DIG_OTHER);
    PA_ADD_OPTION(NOTIFICATIONS);
}



//  Screen checks

//  Where the pictures of finds and walls go (made on first use). A folder that
//  can't be made is not worth stopping the run for: the save then just fails.
static std::string dig_folder(){
    const std::string folder = USER_FILE_PATH() + "MysteriousShardFarmer-Digs";
    try{
        Filesystem::create_directories(folder);
    }catch (const std::exception&){
    }
    return folder;
}

//  The strip along the bottom of the video, laid out like the other
//  programs' overlays: what it's doing on the left, shards and slates in
//  the middle, items found on the right.
class FarmerText{
public:
    void set_text(std::string text, Color color = COLOR_WHITE){
        LockGuard<Mutex> lg(m_lock);
        m_text = std::move(text);
        m_color = color;
    }
    std::string current(Color& color){
        LockGuard<Mutex> lg(m_lock);
        color = m_color;
        return m_text;
    }
private:
    Mutex m_lock;
    std::string m_text;
    Color m_color = COLOR_WHITE;
};

class FarmerOverlay : public OverlayStat{
public:
    static constexpr double STRIP_WIDTH = 0.98;
    static constexpr double STRIP_HEIGHT = 0.075;
    static constexpr double STRIP_TOP = 1.0 - 0.075 - 0.03;

    FarmerOverlay(VideoOverlay& overlay)
        : m_overlay(overlay)
        , m_slots{
            Slot(0.010, STRIP_TOP + 0.032, 2.0), Slot(0.010, STRIP_TOP + 0.062, 1.6),
            Slot(0.300, STRIP_TOP + 0.032, 2.0), Slot(0.300, STRIP_TOP + 0.062, 1.6),
            Slot(0.540, STRIP_TOP + 0.032, 1.6), Slot(0.540, STRIP_TOP + 0.062, 1.6),
        }
    {
        ImageRGB32 shade(4, 4);
        shade.fill(0xb4000000);     //  black, about 70% opaque
        m_background = std::make_unique<OverlayImageScope>(
            overlay, std::move(shade), ImageFloatBox(0, STRIP_TOP, STRIP_WIDTH, STRIP_HEIGHT)
        );
        phase.set_text("Starting");
        shards.set_text("Slates: 0", COLOR_CYAN);
        items.set_text("Items: none yet");
        overlay.add_stat(*this);
    }
    ~FarmerOverlay(){
        m_overlay.remove_stat(*this);
        for (Slot& slot : m_slots){
            if (slot.shown >= 0){
                remove_buffer(slot, slot.shown);
            }
        }
    }

    FarmerText phase;       //  top left
    FarmerText detail;      //  under it
    FarmerText shards;      //  top middle
    FarmerText counts;      //  under it
    FarmerText items;       //  top right
    FarmerText items_more;  //  under it

    virtual OverlayStatSnapshot get_current() override{
        FarmerText* sources[] = {&phase, &detail, &shards, &counts, &items, &items_more};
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
static FarmerOverlay* g_ui = nullptr;
static void ui_phase(const std::string& text){
    if (g_ui != nullptr){
        g_ui->phase.set_text(text);
    }
}
static void ui_detail(const std::string& text){
    if (g_ui != nullptr){
        g_ui->detail.set_text(text);
    }
}

bool MysteriousShardFarmer::dig_screen_shown(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    return frame && UndergroundTemplates::instance().is_dig_screen(*frame.frame);
}
bool MysteriousShardFarmer::dialog_shown(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    return frame && UndergroundTemplates::is_dialog_shown(*frame.frame);
}



//  Knowing where the player is

namespace{

//  What the screen is showing.
enum class Scene{
    TUNNEL,     //  The underground HUD is up: walking in the tunnels.
    HIDEAWAY,   //  The HUD is up and the minimap marker is inside a hideaway.
    DIG,        //  The dig screen.
    BATTLE,     //  A battle's Battle/Pokemon/Bag/Run menu.
    BLACK,      //  A black screen between places.
    TEXT,       //  A white text box and nothing else that's known.
    OTHER,      //  Anything else: the surface, a menu, a battle in motion.
};

//  The underground HUD draws the minimap's frame and the gauge bar under it
//  as thin mint lines (about 147,204,165), each some 265px long at 720p.
//  They show in the tunnels and in the hideaways, with or without a text
//  box, and not on the dig screen, in battles, in menus or on the surface.
//  Measured on 44 tunnel frames (shortest line 161px) against 281 dig, battle
//  and menu frames (longest 28px). There was no picture of the surface to
//  measure, so only thin lines that stop where the frame stops count: grass
//  and other scenery fill whole areas or cross the whole box.
bool underground_hud_in(const ImageViewRGB32& frame){
    if (!frame){
        return false;
    }
    ImageViewRGB32 region = extract_box_reference(frame, ImageFloatBox(0.0, 0.25, 0.25, 0.10));
    if (!region){
        return false;
    }
    const size_t W = 320;
    const size_t H = 72;
    //  A line's rows are 160 to 285px long. Anything over MAX_RUN runs past
    //  the frame's right end, and anything over MAX_THICKNESS rows is an area.
    const size_t MIN_RUN = 130;
    const size_t MAX_RUN = 295;
    const size_t MAX_THICKNESS = 12;
    ImageRGB32 scaled = region.scale_to(W, H);
    const ImageViewRGB32& view = scaled;
    bool on[H] = {};
    bool wide[H] = {};
    for (size_t y = 0; y < H; y++){
        size_t best = 0;
        size_t run = 0;
        for (size_t x = 0; x < W; x++){
            uint32_t pixel = view.pixel(x, y);
            int r = (pixel >> 16) & 0xff;
            int g = (pixel >> 8) & 0xff;
            int b = pixel & 0xff;
            if (g > 140 && g - r > 18 && g - b > 8 && g - b < 100){
                run++;
                best = std::max(best, run);
            }else{
                run = 0;
            }
        }
        on[y] = best >= MIN_RUN;
        wide[y] = best > MAX_RUN;
    }
    //  Rows less than three apart belong to the same line. A line counts when
    //  it's thin, no row of it is too long, and it isn't cut off by the box.
    size_t lines = 0;
    size_t row = 0;
    while (row < H){
        if (!on[row]){
            row++;
            continue;
        }
        size_t first = row;
        size_t last = row;
        bool too_wide = wide[row];
        size_t off = 0;
        for (row++; row < H && off < 3; row++){
            if (on[row]){
                last = row;
                off = 0;
                too_wide = too_wide || wide[row];
            }else{
                off++;
            }
        }
        if (!too_wide && first > 0 && last + 1 < H && last - first < MAX_THICKNESS){
            lines++;
        }
    }
    return lines >= 2;
}

//  On the minimap a Pokemon Hideaway is a filled lime and cyan square, and
//  the tunnels are thin lines on dark brown. The player's marker always sits
//  at the same spot, so look at what's around it. Inside the hideaway by the
//  entrance 63% of the square around the marker is filled; in the tunnels
//  26% at most, right outside its doorway.
const double HIDEAWAY_MIN_SHARE = 0.40;
double hideaway_share(const ImageViewRGB32& frame){
    ImageViewRGB32 region = extract_box_reference(frame, minimap_box());
    if (!region){
        return 0;
    }
    ImageRGB32 scaled = region.scale_to(MINIMAP_WIDTH, MINIMAP_HEIGHT);
    const ImageViewRGB32& map = scaled;
    const int HALF = 12;
    size_t filled = 0;
    size_t total = 0;
    for (int y = MINIMAP_PLAYER_Y - HALF; y <= MINIMAP_PLAYER_Y + HALF; y++){
        for (int x = MINIMAP_PLAYER_X - HALF; x <= MINIMAP_PLAYER_X + HALF; x++){
            if (x < 0 || y < 0 || x >= MINIMAP_WIDTH || y >= MINIMAP_HEIGHT){
                continue;
            }
            uint32_t pixel = map.pixel((size_t)x, (size_t)y);
            int r = (pixel >> 16) & 0xff;
            int g = (pixel >> 8) & 0xff;
            int b = pixel & 0xff;
            bool lime = g > 170 && b < 110 && g - r > 40;
            bool cyan = b > 190 && r < 90 && g > 110;
            total++;
            if (lime || cyan){
                filled++;
            }
        }
    }
    return total > 0 ? (double)filled / total : 0;
}

//  The four buttons of the battle menu, down the right side: Battle (red),
//  Pokemon (green), Bag (yellow) and Run (blue). Same places and colours as
//  the stock battle menu detector, which also wants the status boxes and
//  misses the menu when those are still sliding in.
bool battle_menu_in(const ImageViewRGB32& frame){
    struct Button{
        double y;
        FloatPixel colour;
    };
    const Button BUTTONS[4] = {
        {0.585 + 0 * 0.1075, {0.541961, 0.231317, 0.226722}},
        {0.585 + 1 * 0.1075, {0.255944, 0.582771, 0.161285}},
        {0.585 + 2 * 0.1075, {0.485857, 0.414946, 0.099197}},
        {0.585 + 3 * 0.1075, {0.250977, 0.269868, 0.479155}},
    };
    for (const Button& button : BUTTONS){
        ImageViewRGB32 box = extract_box_reference(frame, ImageFloatBox(0.817, button.y, 0.150, 0.070));
        if (!box){
            return false;
        }
        ImageStats stats = image_stats(box);
        double stddev = stats.stddev.sum();
        if (stddev < 30 || stddev > 150){
            return false;
        }
        double average = stats.average.sum();
        if (average <= 0){
            return false;
        }
        FloatPixel actual = stats.average / average;
        if (euclidean_distance(actual, button.colour) > 0.2){
            return false;
        }
    }
    return true;
}

Scene scene_of(const ImageViewRGB32& frame){
    if (underground_hud_in(frame)){
        return hideaway_share(frame) >= HIDEAWAY_MIN_SHARE ? Scene::HIDEAWAY : Scene::TUNNEL;
    }
    if (UndergroundTemplates::instance().is_dig_screen(frame)){
        return Scene::DIG;
    }
    if (battle_menu_in(frame)){
        return Scene::BATTLE;
    }
    BlackScreenDetector black;
    if (black.detect(frame)){
        return Scene::BLACK;
    }
    if (UndergroundTemplates::is_dialog_shown(frame)){
        return Scene::TEXT;
    }
    return Scene::OTHER;
}

//  Walking in the tunnels, as expected.
bool in_tunnels(const ImageViewRGB32& frame){
    return underground_hud_in(frame) && hideaway_share(frame) < HIDEAWAY_MIN_SHARE;
}

//  The + wheel of registered items: four slots around the stick icon.
//  A coarse 6x6 colour grid of the Explorer Kit's icon (helmet, shovel and
//  box on a white tile), taken from the author's screenshot of the wheel.
const int KIT_GRID[36][3] = {
    {255,255,255},{255,255,255},{255,255,255},{255,255,255},{255,255,255},{255,255,255},
    {255,255,255},{237,236,232},{169,167,152},{240,240,239},{245,245,244},{255,255,255},
    {255,255,255},{205,206,199},{135,146,130},{164,150,91},{151,146,110},{255,255,255},
    {255,255,255},{224,225,224},{224,231,229},{168,187,187},{143,163,160},{255,255,255},
    {255,255,255},{181,172,157},{155,150,128},{154,126,102},{185,194,193},{255,255,255},
    {255,255,255},{255,255,255},{255,255,254},{255,255,255},{255,255,255},{255,255,255},
};
const double WHEEL_SLOT_HALF_W = 0.0474;
const double WHEEL_SLOT_HALF_H = 0.0846;
//  Finds the slot holding the Explorer Kit and returns the stick direction
//  for it. Falls back to left, where it was when this was written.
JoystickPosition explorer_kit_slot(SingleSwitchProgramEnvironment& env, const VideoSnapshot& wheel){
    struct Slot{ const char* name; double x; double y; JoystickPosition dir; };
    const Slot SLOTS[4] = {
        {"up",    0.4997, 0.1642, {0, +1}},
        {"left",  0.3593, 0.4129, {-1, 0}},
        {"right", 0.6407, 0.4129, {+1, 0}},
        {"down",  0.4997, 0.6617, {0, -1}},
    };
    const JoystickPosition FALLBACK{-1, 0};
    if (!wheel){
        env.log("No picture of the + wheel. Picking the left slot.", COLOR_ORANGE);
        return FALLBACK;
    }
    double best = 1e9;
    double second = 1e9;
    size_t best_index = 1;
    for (size_t i = 0; i < 4; i++){
        const Slot& slot = SLOTS[i];
        ImageFloatBox box(slot.x - WHEEL_SLOT_HALF_W, slot.y - WHEEL_SLOT_HALF_H, 2 * WHEEL_SLOT_HALF_W, 2 * WHEEL_SLOT_HALF_H);
        ImageViewRGB32 region = extract_box_reference(*wheel.frame, box);
        if (!region){
            continue;
        }
        ImageRGB32 scaled = region.scale_to(168, 168);
        const ImageViewRGB32& view = scaled;
        double distance = 0;
        for (size_t gy = 0; gy < 6; gy++){
            for (size_t gx = 0; gx < 6; gx++){
                double sum[3] = {0, 0, 0};
                for (size_t y = gy * 28; y < gy * 28 + 28; y++){
                    for (size_t x = gx * 28; x < gx * 28 + 28; x++){
                        uint32_t pixel = view.pixel(x, y);
                        sum[0] += (pixel >> 16) & 0xff;
                        sum[1] += (pixel >> 8) & 0xff;
                        sum[2] += pixel & 0xff;
                    }
                }
                const int* want = KIT_GRID[gy * 6 + gx];
                for (size_t c = 0; c < 3; c++){
                    distance += std::abs(sum[c] / (28 * 28) - want[c]);
                }
            }
        }
        distance /= 36 * 3;
        if (distance < best){
            second = best;
            best = distance;
            best_index = i;
        }else if (distance < second){
            second = distance;
        }
    }
    //  On the screenshot the kit's slot matched at 0 and the others at 23
    //  or more.
    if (best > 14 || second - best < 8){
        env.log(
            "Couldn't tell which slot holds the Explorer Kit (best " + tostr_fixed(best, 1) +
            ", next " + tostr_fixed(second, 1) + "). Picking the left slot.", COLOR_ORANGE
        );
        return FALLBACK;
    }
    env.log(
        std::string("Explorer Kit is in the ") + SLOTS[best_index].name + " slot (" +
        tostr_fixed(best, 1) + " against " + tostr_fixed(second, 1) + ")."
    );
    return SLOTS[best_index].dir;
}

//  Set when the player has left the tunnels (a hideaway, or somewhere that
//  can't be recognised), so every walking loop stops and the trip ends.
bool g_trip_over = false;
bool g_hideaway = false;
//  Trips in a row where the tunnels never showed up.
size_t g_failed_arrivals = 0;
bool g_surface_pictured = false;

//  Keep a picture of anything unexpected, so it can be looked at later.
void save_trouble_picture(SingleSwitchProgramEnvironment& env, const ImageViewRGB32& frame, const std::string& tag){
    static size_t saved = 0;
    if (!frame || ++saved > 60){
        return;
    }
    std::string name = "MysteriousShardFarmer-" + tag + "-" + now_to_filestring() + ".png";
    frame.save(name);
    env.log("Saved " + name, COLOR_ORANGE);
}

//  Gets back to a screen we know after something unexpected: waits out black
//  screens, runs from a wild battle, and backs out of text boxes and menus.
//  Returns the scene it ended on. On the surface that's OTHER.
Scene recover(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    const auto start = std::chrono::steady_clock::now();
    Scene scene = Scene::OTHER;
    size_t unknown = 0;
    size_t battles = 0;
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(90)){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame){
            context.wait_for(std::chrono::milliseconds(500));
            continue;
        }
        scene = scene_of(*frame.frame);
        if (scene == Scene::TUNNEL || scene == Scene::HIDEAWAY || scene == Scene::DIG){
            return scene;
        }
        if (scene == Scene::BATTLE){
            if (battles >= 3){
                return scene;
            }
            battles++;
            unknown = 0;
            env.log("In a wild battle. Running away.", COLOR_ORANGE);
            if (battles == 1){
                save_trouble_picture(env, *frame.frame, "Battle");
            }
            //  B backs out of any menu, and holding Down ends on Run, the
            //  last choice.
            pbf_mash_button(context, BUTTON_B, 3000ms);
            pbf_press_dpad(context, DPAD_DOWN, 3000ms, 0ms);
            context.wait_for_all_requests();
            run_from_battle(env.console, context, 10000ms);
            continue;
        }
        if (scene == Scene::BLACK){
            context.wait_for(std::chrono::milliseconds(500));
            continue;
        }
        //  A text box, or something unknown. B moves text on and closes
        //  menus without choosing anything.
        unknown++;
        if (unknown > 40){
            return scene;
        }
        if (scene == Scene::TEXT || unknown % 4 == 0){
            pbf_press_button(context, BUTTON_B, 100ms, 400ms);
        }else{
            context.wait_for(std::chrono::milliseconds(500));
        }
    }
    return scene;
}

//  Call when a frame doesn't show the player walking in the tunnels. Looks
//  again, deals with whatever it is, and returns true if the player is back
//  in the tunnels (the caller should take a fresh frame). False means this
//  trip is over.
bool sort_out(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    if (g_trip_over){
        return false;
    }
    //  One frame can catch a flash or a fade, so look again first.
    context.wait_for_all_requests();
    context.wait_for(std::chrono::milliseconds(400));
    VideoSnapshot frame = env.console.video().snapshot();
    Scene scene = frame ? scene_of(*frame.frame) : Scene::OTHER;
    if (scene == Scene::TUNNEL || scene == Scene::DIG){
        return true;
    }
    if (scene != Scene::HIDEAWAY){
        env.log("Not in the tunnels any more. Sorting out the screen.", COLOR_ORANGE);
        if (frame){
            save_trouble_picture(env, *frame.frame, "Lost");
        }
        scene = recover(env, context);
        if (scene == Scene::TUNNEL || scene == Scene::DIG){
            env.log("Back in the tunnels.");
            return true;
        }
        context.wait_for_all_requests();
        frame = env.console.video().snapshot();
    }
    if (scene == Scene::HIDEAWAY){
        env.log("Walked into a Pokemon Hideaway. Ending this trip to get out.", COLOR_ORANGE);
        g_hideaway = true;
        if (frame){
            save_trouble_picture(env, *frame.frame, "Hideaway");
        }
    }else{
        env.log("Can't tell where the player is. Ending this trip.", COLOR_RED);
    }
    g_trip_over = true;
    return false;
}

//  Waits for the underground HUD to show.
bool wait_for_hud(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, std::chrono::milliseconds timeout
){
    const auto start = std::chrono::steady_clock::now();
    while (true){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && underground_hud_in(*frame.frame)){
            return true;
        }
        if (std::chrono::steady_clock::now() - start > timeout){
            return false;
        }
        context.wait_for(std::chrono::milliseconds(500));
    }
}

//  X, R, then confirm. Returns false if the menu never opened, which means
//  the player isn't standing free in the overworld.
bool save_from_overworld(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    pbf_press_button(context, BUTTON_X, 160ms, 840ms);
    context.wait_for_all_requests();
    MenuDetector menu;
    bool open = false;
    for (size_t c = 0; c < 16 && !open; c++){
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && menu.detect(*frame.frame)){
            open = true;
        }else{
            context.wait_for(std::chrono::milliseconds(500));
        }
    }
    if (!open){
        return false;
    }
    env.log("Detected menu.");
    context.wait_for(std::chrono::milliseconds(100));
    pbf_press_button(context, BUTTON_R, 80ms, 2000ms);
    pbf_press_button(context, BUTTON_ZL, 80ms, 5000ms);
    context.wait_for_all_requests();
    return true;
}

//  Dark pixels in the text area. The count grows while a message prints.
size_t text_ink(const ImageViewRGB32& frame){
    ImageViewRGB32 box = extract_box_reference(frame, UndergroundTemplates::dialog_text_box());
    size_t ink = 0;
    for (size_t y = 0; y < box.height(); y += 2){
        for (size_t x = 0; x < box.width(); x += 2){
            uint32_t pixel = box.pixel(x, y);
            uint32_t r = (pixel >> 16) & 0xff;
            uint32_t g = (pixel >> 8) & 0xff;
            uint32_t b = pixel & 0xff;
            if (r < 128 && g < 128 && b < 128){
                ink++;
            }
        }
    }
    return ink;
}

//  Messages print a letter at a time. Waits until the text box stops
//  changing and returns that frame, or an empty one if the box went away.
VideoSnapshot wait_for_text(SingleSwitchProgramEnvironment& env, ProControllerContext& context, VideoSnapshot frame){
    size_t last = text_ink(*frame.frame);
    for (size_t c = 0; c < 8; c++){
        context.wait_for(std::chrono::milliseconds(300));
        VideoSnapshot next = env.console.video().snapshot();
        if (!next){
            break;
        }
        if (!UndergroundTemplates::is_dialog_shown(*next.frame)){
            return VideoSnapshot();
        }
        size_t now = text_ink(*next.frame);
        size_t change = now > last ? now - last : last - now;
        frame = std::move(next);
        last = now;
        if (change <= 4 && now > 0){
            break;
        }
    }
    return frame;
}

//  The message in the text box, in lower case on one line.
std::string read_text_box(const ImageViewRGB32& frame){
    ImageRGB32 text = to_blackwhite_rgb32_range(
        extract_box_reference(frame, UndergroundTemplates::dialog_text_box()),
        true, 0xff000000, 0xff808080
    );
    std::string raw = OCR::ocr_read(Language::English, text, OCR::PageSegMode::SINGLE_BLOCK);
    std::string line;
    for (char ch : raw){
        line += (ch == '\n' || ch == '\r') ? ' ' : (char)std::tolower((unsigned char)ch);
    }
    return line;
}

//  "Something pinged in the wall! 3 confirmed!" opens every dig: how many
//  items the wall holds. -1 when it couldn't be read.
static int g_wall_items = -1;

//  In place of the old 3 s wait at the start of a dig: read the item count
//  from the opening text box while it shows, then wait out the rest of the
//  3 s so the box has gone before the cursor moves.
static void read_item_count(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    g_wall_items = -1;
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2500)){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && UndergroundTemplates::is_dialog_shown(*frame.frame)){
            std::string line = read_text_box(*frame.frame);
            size_t pos = line.find("confirmed");
            if (pos != std::string::npos){
                //  The number just before "confirmed".
                size_t end = pos;
                while (end > 0 && !std::isdigit((unsigned char)line[end - 1])){
                    end--;
                }
                size_t begin = end;
                while (begin > 0 && std::isdigit((unsigned char)line[begin - 1])){
                    begin--;
                }
                if (begin < end && end - begin <= 2 && pos - end <= 3){
                    g_wall_items = std::stoi(line.substr(begin, end - begin));
                    env.log("Text box: " + line + " -> " + std::to_string(g_wall_items) + " item(s) in this wall.", COLOR_BLUE);
                    break;
                }
            }
        }
        context.wait_for(std::chrono::milliseconds(200));
    }
    auto spent = std::chrono::steady_clock::now() - start;
    if (spent < std::chrono::milliseconds(3000)){
        context.wait_for(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::milliseconds(3000) - spent));
    }
    if (g_wall_items < 0){
        env.log("Couldn't read how many items this wall holds.", COLOR_ORANGE);
    }
}

//  Dig spots that keep failing, by where they show on the minimap when the
//  trip begins. The spots are re-rolled on every trip, but from a fixed set
//  of places, and a few of those can't be dug: the one above the arrival
//  point sits beside a hideaway's doorway. Kept while the program stays open.
struct SpotRecord{
    int x;
    int y;
    int failures;
    int digs;
};
std::vector<SpotRecord> g_spot_records;
const int SPOT_RECORD_RADIUS = 3;
const int SPOT_MAX_FAILURES = 3;

SpotRecord& spot_record(int x, int y){
    for (SpotRecord& record : g_spot_records){
        if (std::abs(record.x - x) <= SPOT_RECORD_RADIUS && std::abs(record.y - y) <= SPOT_RECORD_RADIUS){
            return record;
        }
    }
    g_spot_records.push_back(SpotRecord{x, y, 0, 0});
    return g_spot_records.back();
}
bool spot_is_bad(int x, int y){
    for (const SpotRecord& record : g_spot_records){
        if (std::abs(record.x - x) <= SPOT_RECORD_RADIUS && std::abs(record.y - y) <= SPOT_RECORD_RADIUS){
            return record.digs == 0 && record.failures >= SPOT_MAX_FAILURES;
        }
    }
    return false;
}

}



//  Travel

void MysteriousShardFarmer::go_underground(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ui_phase("Going underground");
    MysteriousShardFarmer_Descriptor::Stats& stats = env.current_stats<MysteriousShardFarmer_Descriptor::Stats>();
    env.log("Going underground.");
    g_trip_over = false;
    g_hideaway = false;

    bool arrived = false;
    for (size_t attempt = 0; attempt < 3 && !arrived; attempt++){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        Scene scene = frame ? scene_of(*frame.frame) : Scene::OTHER;
        if (scene == Scene::BATTLE || scene == Scene::BLACK || scene == Scene::TEXT){
            //  Get clear of it before using the kit.
            scene = recover(env, context);
        }
        if (scene == Scene::TUNNEL || scene == Scene::HIDEAWAY){
            env.log("Already underground.", COLOR_ORANGE);
            arrived = true;
            break;
        }
        if (scene == Scene::DIG){
            env.log("Dig screen detected.", COLOR_BLUE);
            read_item_count(env, context);
            dig_site(env, context);
            continue;
        }
        if (attempt > 0){
            //  The kit didn't work from here. The way up from the tunnels
            //  also leads out of most other places underground.
            pbf_mash_button(context, BUTTON_B, 2000ms);
            pbf_press_button(context, BUTTON_Y, 300ms, 500ms);
            pbf_press_dpad(context, DPAD_DOWN, 300ms, 500ms);
            pbf_press_button(context, BUTTON_A, 300ms, 500ms);
            pbf_press_button(context, BUTTON_A, 300ms, 500ms);
            pbf_press_button(context, BUTTON_A, 300ms, 500ms);
            pbf_wait(context, 5000ms);
            pbf_mash_button(context, BUTTON_B, 1500ms);
        }
        //  + opens the wheel of registered items. Tilt the stick toward the
        //  Explorer Kit's slot; its text box comes up as before.
        pbf_press_button(context, BUTTON_PLUS, 300ms, 900ms);
        context.wait_for_all_requests();
        {
            VideoSnapshot wheel = env.console.video().snapshot();
            JoystickPosition toward = explorer_kit_slot(env, wheel);
            pbf_move_left_joystick(context, toward, 300ms, 1200ms);
        }
        pbf_press_button(context, BUTTON_A, 300ms, 500ms);
        pbf_press_dpad(context, DPAD_DOWN, 300ms, 300ms);
        pbf_press_dpad(context, DPAD_DOWN, 300ms, 300ms);
        pbf_press_button(context, BUTTON_A, 300ms, 200ms);
        pbf_press_button(context, BUTTON_A, 300ms, 200ms);
        pbf_wait(context, 5000ms);
        arrived = wait_for_hud(env, context, std::chrono::seconds(8));
        if (!arrived){
            env.log("The tunnels didn't show up after using the Explorer Kit.", COLOR_ORANGE);
            context.wait_for_all_requests();
            VideoSnapshot now = env.console.video().snapshot();
            if (now){
                save_trouble_picture(env, *now.frame, "NotUnderground");
            }
        }
    }
    if (arrived){
        g_failed_arrivals = 0;
    }else{
        g_failed_arrivals++;
        stats.m_errors++;
        env.update_stats();
        env.log("Couldn't confirm the trip underground. Carrying on as before.", COLOR_RED);
    }
    pbf_move_left_joystick(context, {0, +1}, 500ms, 300ms);
}

void MysteriousShardFarmer::return_to_surface(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ui_phase("Going back up and saving");
    MysteriousShardFarmer_Descriptor::Stats& stats = env.current_stats<MysteriousShardFarmer_Descriptor::Stats>();
    env.log("Returning to the surface.");

    //  Y, down, A, A, A is the way up.
    auto way_up = [&]{
        pbf_press_button(context, BUTTON_Y, 300ms, 500ms);
        pbf_press_dpad(context, DPAD_DOWN, 300ms, 500ms);
        pbf_press_button(context, BUTTON_A, 300ms, 500ms);
        pbf_press_button(context, BUTTON_A, 300ms, 500ms);
        pbf_press_button(context, BUTTON_A, 300ms, 500ms);
        pbf_wait(context, 5000ms);
    };

    //  Save on the surface after every trip, so nothing found is lost. Only
    //  save once the underground HUD is gone, and take the way up again
    //  while it's still there.
    bool saved = false;
    size_t ups = 0;
    size_t failed_saves = 0;
    for (size_t attempt = 0; attempt < 10 && !saved; attempt++){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        Scene scene = frame ? scene_of(*frame.frame) : Scene::OTHER;
        if (scene == Scene::DIG){
            env.log("Dig screen detected.", COLOR_BLUE);
            read_item_count(env, context);
            dig_site(env, context);
            continue;
        }
        if (scene == Scene::BATTLE || scene == Scene::BLACK || scene == Scene::TEXT){
            recover(env, context);
            continue;
        }
        if (scene == Scene::TUNNEL || scene == Scene::HIDEAWAY){
            if (ups >= 4){
                save_trouble_picture(env, *frame.frame, "StillUnderground");
                break;
            }
            if (ups > 0){
                env.log("Still underground. Taking the way up again.", COLOR_ORANGE);
                pbf_mash_button(context, BUTTON_B, 1500ms);
            }
            ups++;
            way_up();
            continue;
        }

        //  No underground HUD, battle or text box: this should be the surface.
        if (!g_surface_pictured && ups > 0 && frame){
            //  One picture of the surface per run, to check the HUD test against.
            g_surface_pictured = true;
            save_trouble_picture(env, *frame.frame, "Surface");
        }
        env.log("Saving the game.");
        if (save_from_overworld(env, context)){
            saved = true;
            break;
        }
        failed_saves++;
        env.log("Couldn't open the menu to save. Sorting out the screen.", COLOR_ORANGE);
        context.wait_for_all_requests();
        VideoSnapshot now = env.console.video().snapshot();
        if (now){
            save_trouble_picture(env, *now.frame, "NoSaveMenu");
        }
        Scene after = recover(env, context);
        if (after == Scene::OTHER && failed_saves == 2){
            //  Somewhere underground without the HUD. The way up may still work.
            env.log("Trying the way up from here.", COLOR_ORANGE);
            way_up();
        }
    }
    if (!saved){
        env.log("Couldn't save after this trip.", COLOR_RED);
        stats.m_errors++;
        env.update_stats();
    }
    pbf_mash_button(context, BUTTON_B, 1500ms);
    pbf_wait(context, 500ms);
}

void MysteriousShardFarmer::search(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Searching for a dig spot.");

    const JoystickPosition UP_LEFT{-1, +1};
    const JoystickPosition CENTER{0, 0};

    for (size_t step = 0; step < SEARCH_STEPS; step++){
        //  Keep walking up-left along the wall while pressing R then A.
        //  A at a bulging wall answers "Yes" to digging into it.
        pbf_controller_state(context, BUTTON_R,    DPAD_NONE, UP_LEFT, CENTER, 100ms);
        pbf_controller_state(context, BUTTON_NONE, DPAD_NONE, UP_LEFT, CENTER, 50ms);
        pbf_controller_state(context, BUTTON_A,    DPAD_NONE, UP_LEFT, CENTER, 100ms);
        pbf_controller_state(context, BUTTON_NONE, DPAD_NONE, UP_LEFT, CENTER, 50ms);

        if (!dig_screen_shown(env, context)){
            continue;
        }

        env.log("Dig screen detected.", COLOR_BLUE);
        read_item_count(env, context);
        dig_site(env, context);
    }
}



bool MysteriousShardFarmer::try_dig_facing(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const JoystickPosition& direction
){
    if (g_trip_over){
        return false;
    }
    pbf_move_left_joystick(context, direction, 80ms, 200ms);
    pbf_press_button(context, BUTTON_A, 80ms, 700ms);
    //  The message prints a letter at a time, so give the Yes/No box a
    //  moment to show up before deciding the wall is plain.
    VideoSnapshot question;
    bool dialog = false;
    for (size_t c = 0; c < 3 && !dialog; c++){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame){
            pbf_wait(context, 300ms);
            continue;
        }
        if (UndergroundTemplates::instance().is_dig_screen(*frame.frame)){
            env.log("Dig screen detected.", COLOR_BLUE);
            read_item_count(env, context);
            dig_site(env, context);
            return true;
        }
        //  A doorway or a wild Pokemon can take the player out of the
        //  tunnels. Only a text box in the tunnels is the wall's question:
        //  a battle has text boxes too.
        if (!in_tunnels(*frame.frame)){
            if (!sort_out(env, context)){
                return false;
            }
            continue;
        }
        dialog = UndergroundTemplates::is_dialog_shown(*frame.frame);
        if (dialog){
            question = std::move(frame);
        }else{
            pbf_wait(context, 300ms);
        }
    }
    if (!dialog){
        return false;
    }
    //  Read the message once it has finished printing. Answering Yes at the
    //  Secret Base's door walks the player into it.
    question = wait_for_text(env, context, std::move(question));
    if (question){
        std::string line = read_text_box(*question.frame);
        env.log("Text box after A: " + line);
        if (line.find("secret") != std::string::npos || line.find("base") != std::string::npos){
            env.log("That's the Secret Base, not a dig spot. Answering No.", COLOR_ORANGE);
            pbf_mash_button(context, BUTTON_B, 1500ms);
            return false;
        }
    }
    env.log("Text box after A. Answering Yes.", COLOR_BLUE);
    //  "The wall is bulging slightly. Would you like to try digging into it?"
    //  Yes is selected by default. The first A may only finish the text,
    //  so press again while the box is still up. Never touch the stick
    //  here: that moves the cursor to No.
    pbf_press_button(context, BUTTON_A, 80ms, 600ms);
    for (size_t c = 0; c < 6; c++){
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame){
            pbf_wait(context, 300ms);
            continue;
        }
        if (UndergroundTemplates::instance().is_dig_screen(*frame.frame)){
            env.log("Dig screen detected.", COLOR_BLUE);
            read_item_count(env, context);
            dig_site(env, context);
            return true;
        }
        //  Only for a text box in the tunnels, never in a battle.
        if (UndergroundTemplates::is_dialog_shown(*frame.frame) && underground_hud_in(*frame.frame)){
            pbf_press_button(context, BUTTON_A, 80ms, 600ms);
        }else{
            pbf_wait(context, 300ms);
        }
    }
    for (size_t c = 0; c < 10; c++){
        if (dig_screen_shown(env, context)){
            env.log("Dig screen detected.", COLOR_BLUE);
            read_item_count(env, context);
            dig_site(env, context);
            return true;
        }
        pbf_wait(context, 400ms);
    }
    //  Some other message. Save what it was, then clear it.
    {
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame){
            std::string name = "MysteriousShardFarmer-NoDigScreen-" + now_to_filestring() + ".png";
            frame.frame->save(name);
            env.log("No dig screen after Yes. Saved " + name, COLOR_ORANGE);
            if (!in_tunnels(*frame.frame) && !sort_out(env, context)){
                return false;
            }
        }
    }
    pbf_mash_button(context, BUTTON_B, 1500ms);
    return false;
}
bool MysteriousShardFarmer::sweep_wall(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    int map_dx, int map_dy
){
    //  The diamond only marks the area. Walk a few short steps toward it,
    //  pressing A into the walls on its side at each step.
    const JoystickPosition UP{0, +1};
    const JoystickPosition DOWN{0, -1};
    const JoystickPosition LEFT{-1, 0};
    const JoystickPosition RIGHT{+1, 0};

    std::vector<JoystickPosition> faces;
    JoystickPosition along;
    if (std::abs(map_dx) > std::abs(map_dy)){
        //  Off to one side: that side's wall, sliding up and down.
        faces.push_back(map_dx < 0 ? LEFT : RIGHT);
        along = map_dy > 0 ? DOWN : UP;
    }else{
        //  Above or below: either side wall, plus the wall above when the
        //  diamond is above. Walk toward it.
        if (map_dy < 0){
            faces.push_back(UP);
        }
        faces.push_back(map_dx <= 0 ? LEFT : RIGHT);
        faces.push_back(map_dx <= 0 ? RIGHT : LEFT);
        along = map_dy > 0 ? DOWN : UP;
    }
    env.log(
        "Searching along the wall (diamond at " + std::to_string(map_dx) + ", " +
        std::to_string(map_dy) + ").",
        COLOR_BLUE
    );
    for (size_t step = 0; step < 4; step++){
        for (const JoystickPosition& face : faces){
            if (try_dig_facing(env, context, face)){
                return true;
            }
            if (g_trip_over){
                return false;
            }
        }
        pbf_move_left_joystick(context, along, 200ms, 100ms);
        //  The sparkle may show from here even if it didn't before.
        if (dig_at_ping(env, context, 1)){
            return true;
        }
        if (g_trip_over){
            return false;
        }
    }
    return false;
}
bool MysteriousShardFarmer::try_dig_here(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  Face each way and press A. Dig spots are never in the bottom wall.
    const JoystickPosition DIRECTIONS[3] = {{0, +1}, {-1, 0}, {+1, 0}};
    for (const JoystickPosition& direction : DIRECTIONS){
        if (try_dig_facing(env, context, direction)){
            return true;
        }
    }
    return false;
}
PingReading MysteriousShardFarmer::ping(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    //  The sparkle pulses, so keep the biggest one seen over a couple of seconds.
    pbf_press_button(context, BUTTON_R, 100ms, 300ms);
    context.wait_for_all_requests();
    PingReading best;
    for (size_t c = 0; c < 12; c++){
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame){
            PingReading reading = find_ping(*frame.frame);
            if (reading.found && reading.area > best.area){
                best = reading;
            }
        }
        context.wait_for(std::chrono::milliseconds(150));
    }
    env.log("R ping: " + best.to_str());
    return best;
}
//  How far above the player a sparkle in a side wall shows when the player
//  stands level with it. (The walls are drawn with height.)
static const double SIDE_WALL_OFFSET = 0.09;

//  Set by dig_at_ping when the pinged spot is on the far side of a wall, so
//  searching along the wall here would only waste time.
static bool g_spot_behind_wall = false;
//  The wall starts with 49 strength; a pick strike takes 1, a hammer
//  strike 2. Counted per wall, to check against the crack and to budget.
const int WALL_STRENGTH = 49;
static int g_wall_used = 0;
//  Cells the pick opened round finds on this wall. The hammer keeps clear.
static std::vector<std::pair<int, int>> g_find_cells;
//  The count is an estimate: a press during the strike animation can be
//  counted without landing. So never show more than the wall has.
static std::string wall_text(){
    return "Wall used about " + std::to_string(std::min(g_wall_used, WALL_STRENGTH)) +
        " of " + std::to_string(WALL_STRENGTH);
}
//  How close on the minimap (route pixels) before finding the spot with an
//  R ping. Further out, the ping can show a spot on a parallel tunnel that
//  can't be reached from here, so follow the minimap's tunnels until close.
const int PING_RANGE = 6;

static void save_dig_picture(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, const std::string& tag
);

bool MysteriousShardFarmer::dig_at_ping(SingleSwitchProgramEnvironment& env, ProControllerContext& context, size_t rounds){
    ui_phase("Walking to a dig spot");
    ui_detail("");
    g_spot_behind_wall = false;
    //  The sparkle only shows for a moment after R, and R needs time to
    //  recharge. So ping once, remember where the sparkle was, and keep track
    //  of that spot by measuring how far the view scrolls with each step (the
    //  camera follows the player). Walk sideways until lined up or stopped
    //  by a side wall, then up (or along the side wall). When a wall stops
    //  the player, press A towards the spot: that's the bulging wall.
    const JoystickPosition UP{0, +1};
    const JoystickPosition DOWN{0, -1};
    const JoystickPosition LEFT{-1, 0};
    const JoystickPosition RIGHT{+1, 0};

    //  Successful approaches take about 30 s; failing ones used to run on
    //  for over a minute. Cap each approach, and the whole thing.
    const auto start = std::chrono::steady_clock::now();
    //  Rounds that ended unable to get round a corner. Twice means this
    //  spot isn't reachable from here: pinging again only finds it again.
    size_t stuck_rounds = 0;
    for (size_t round = 0; round < rounds; round++){
        if (g_trip_over){
            return false;
        }
        if (round > 0 && std::chrono::steady_clock::now() - start > std::chrono::seconds(50)){
            env.log("Spent too long on this spot.", COLOR_ORANGE);
            break;
        }
        PingReading p = ping(env, context);
        if (!p.found){
            continue;
        }
        double px = p.x;
        double py = p.y;
        const auto round_start = std::chrono::steady_clock::now();

        context.wait_for_all_requests();
        VideoSnapshot previous = env.console.video().snapshot();

        bool blocked_x = false;
        bool blocked_y = false;
        size_t still_x = 0;
        size_t still_y = 0;
        //  Once a sideways step overshoots, we're as lined up as steps allow.
        bool aligned_x = false;
        int last_x_sign = 0;
        //  Steps taken to get round a corner that blocks the way sideways.
        size_t detours = 0;
        const size_t MAX_DETOURS = 5;
        bool got_round = true;
        bool detour_up = false;
        //  Steps out from a side wall, to get past its support beams.
        size_t beam_steps = 0;
        bool away_from_wall = false;
        size_t unmatched = 0;
        for (size_t step = 0; step < 25; step++){
            if (std::chrono::steady_clock::now() - round_start > std::chrono::seconds(30)){
                env.log("This approach is taking too long.", COLOR_ORANGE);
                break;
            }
            double dx = px - PLAYER_SCREEN_X;
            double dy = py - PLAYER_SCREEN_Y;
            int x_sign = dx > 0 ? 1 : -1;
            if (last_x_sign != 0 && x_sign != last_x_sign){
                aligned_x = true;
            }
            bool want_x = !aligned_x && std::abs(dx) > 0.04;
            //  Against a side wall, the sparkle shows about a tile above the
            //  spot the player has to stand at.
            double level = blocked_x ? dy + SIDE_WALL_OFFSET : dy;
            bool want_up = level < -0.03;
            bool want_down = blocked_x && level > 0.03;
            //  Still far off sideways: the player caught a corner. Step
            //  down past it (the open floor runs below the walls) and try
            //  sideways again.
            //  Too far round to reach this way.
            //  A sparkle in the side wall the player is against is about
            //  0.08 to the side, so only further than that is a corner.
            //  (Not after stepping out from a side wall: that's on purpose.)
            if (blocked_x && !away_from_wall && detours >= MAX_DETOURS && std::abs(dx) > 0.12){
                env.log("Can't get round to the pinged spot.", COLOR_ORANGE);
                got_round = false;
                break;
            }
            if (blocked_x && !away_from_wall && std::abs(dx) > 0.12 && detours < MAX_DETOURS){
                detours++;
                //  Go round on the spot's own side: keep stepping that way
                //  (the corridor usually turns towards it) until past the
                //  corner, and only then try once the other way.
                //  Chosen on the first step and kept, so passing the
                //  sparkle's level doesn't turn the player back.
                if (detours == 1){
                    detour_up = dy < 0;
                }
                bool toward_up = detour_up;
                bool step_up = detours < MAX_DETOURS ? toward_up : !toward_up;
                env.log(
                    std::string("Blocked sideways while far from the spot. Stepping ") +
                    (step_up ? "up" : "down") + " to get round (" + std::to_string(detours) + ").", COLOR_ORANGE
                );
                pbf_move_left_joystick(context, step_up ? UP : DOWN, detours < MAX_DETOURS ? 350ms : 1000ms, 150ms);
                context.wait_for_all_requests();
                VideoSnapshot after = env.console.video().snapshot();
                double sx = 0, sy = 0;
                if (previous && after && measure_scroll(*previous.frame, *after.frame, sx, sy)){
                    px += sx;
                    py += sy;
                }
                previous = std::move(after);
                blocked_x = false;
                blocked_y = false;
                still_x = 0;
                still_y = 0;
                continue;
            }

            bool horizontal;
            JoystickPosition direction = UP;
            const char* name = "up";
            if (want_x && !blocked_x){
                horizontal = true;
                last_x_sign = x_sign;
                direction = dx > 0 ? RIGHT : LEFT;
                name = dx > 0 ? "right" : "left";
            }else if ((want_up || want_down) && !blocked_y){
                horizontal = false;
                direction = want_up ? UP : DOWN;
                name = want_up ? "up" : "down";
            }else{
                break;
            }
            env.log(
                "Dig spot offset (" + tostr_fixed(dx, 3) + ", " + tostr_fixed(dy, 3) + "), stepping " +
                name + "."
            );
            //  Small steps when close, so we don't walk past the spot.
            Milliseconds hold = 200ms;
            if (horizontal ? std::abs(dx) < 0.12 : std::abs(level) < 0.12){
                hold = 100ms;
            }
            pbf_move_left_joystick(context, direction, hold, 150ms);
            context.wait_for_all_requests();
            VideoSnapshot current = env.console.video().snapshot();
            if (current && !in_tunnels(*current.frame)){
                //  Walked through a doorway, or a wild Pokemon caught up.
                //  Either way this approach is over.
                sort_out(env, context);
                return false;
            }
            if (!previous || !current){
                previous = std::move(current);
                continue;
            }

            double sx = 0, sy = 0;
            bool matched = measure_scroll(*previous.frame, *current.frame, sx, sy);
            previous = std::move(current);
            if (matched){
                px += sx;
                py += sy;
            }
            //  A fresh sparkle beats the estimate.
            PingReading seen = find_ping(*previous.frame);
            if (seen.found){
                px = seen.x;
                py = seen.y;
            }

            //  No scroll reading at all (the plain stone floor of the big
            //  rooms often gives none): that's not a wall. Keep walking; the
            //  step and time limits still apply.
            if (!matched){
                unmatched++;
                if (unmatched <= 6){
                    continue;
                }
            }
            //  A 100ms step moves about 0.025, and the scroll reading wobbles
            //  by up to about 0.01 when the player is held by a wall.
            bool moved = matched && (horizontal ? std::abs(sx) : std::abs(sy)) > 0.012;
            size_t& still = horizontal ? still_x : still_y;
            if (moved){
                still = 0;
                //  Walking along a side wall: press A into it once level
                //  with the spot.
                double ndx = px - PLAYER_SCREEN_X;
                double ndy = py - PLAYER_SCREEN_Y;
                if (!horizontal && blocked_x && std::abs(ndy + SIDE_WALL_OFFSET) < 0.06){
                    if (away_from_wall){
                        //  Back in against the wall before digging.
                        pbf_move_left_joystick(context, ndx > 0 ? RIGHT : LEFT, 500ms, 150ms);
                        away_from_wall = false;
                    }
                    if (try_dig_facing(env, context, ndx > 0 ? RIGHT : LEFT)){
                        return true;
                    }
                }
                continue;
            }
            //  The first tap in a new direction may only turn the player
            //  round, so it takes two steps without moving to call it a wall.
            if (++still < 2){
                continue;
            }
            //  Walking along a side wall, the wall's support beams stick out
            //  and stop the player. Step a tile out from the wall and try
            //  again before calling it a wall.
            //  Only for a sparkle off to the side (a side wall) that's still
            //  more than a tile away up or down. Lined up under a top-wall
            //  sparkle, the player is already at the wall it's facing.
            if (!horizontal && beam_steps < 2 && std::abs(dx) >= 0.035 && std::abs(dx) < 0.10 && std::abs(dy) > 0.12){
                beam_steps++;
                away_from_wall = true;
                env.log("Stopped beside the side wall. Stepping out from it to get past.", COLOR_ORANGE);
                pbf_move_left_joystick(context, dx < 0 ? RIGHT : LEFT, 400ms, 150ms);   //  A full tile, clear of the beam's foot.
                context.wait_for_all_requests();
                VideoSnapshot after = env.console.video().snapshot();
                double ax = 0, ay = 0;
                if (previous && after && measure_scroll(*previous.frame, *after.frame, ax, ay)){
                    px += ax;
                    py += ay;
                }
                previous = std::move(after);
                still_y = 0;
                continue;
            }
            //  A wall stopped us. Try digging into it.
            if (horizontal){
                blocked_x = true;
            }else{
                blocked_y = true;
            }
            if (try_dig_facing(env, context, direction)){
                return true;
            }
            if (horizontal && py - PLAYER_SCREEN_Y < 0.02 && try_dig_facing(env, context, UP)){
                return true;
            }
            //  Stopped by a wall while the spot is still well above: it's
            //  on the far side of that wall. A reachable spot ends about a
            //  tile up (-0.09).
            if (!horizontal && direction == UP && level < -0.15){
                env.log(
                    "The pinged spot is behind a wall (" + tostr_fixed(level, 3) + " above). Leaving it.",
                    COLOR_ORANGE
                );
                g_spot_behind_wall = true;
                return false;
            }
            //  Against the wall above and lined up: the spot is right here,
            //  give or take a tile. Slide along the wall half a tile at a
            //  time, toward the spot's side first, pressing A at each stop.
            if (!horizontal && direction == UP){
                env.log("Against the wall under the spot. Sliding along it.", COLOR_BLUE);
                JoystickPosition first = dx < 0 ? LEFT : RIGHT;
                JoystickPosition second = dx < 0 ? RIGHT : LEFT;
                //  Offsets in half tiles: +1, +2, then back to -1, -2.
                const int MOVES[4][2] = {{0, 1}, {0, 1}, {1, 3}, {1, 1}};
                for (const auto& m : MOVES){
                    pbf_move_left_joystick(context, m[0] == 0 ? first : second, Milliseconds(180 * m[1]), 150ms);
                    pbf_move_left_joystick(context, UP, 150ms, 100ms);
                    if (try_dig_facing(env, context, UP)){
                        return true;
                    }
                    if (g_trip_over){
                        return false;
                    }
                }
                save_dig_picture(env, context, "top-wall-no-dig");
                break;
            }
        }

        if (g_trip_over){
            return false;
        }
        if (!got_round && ++stuck_rounds >= 2){
            env.log("Couldn't get round to this spot twice. Leaving it.", COLOR_ORANGE);
            return false;
        }
        //  As close as we can get. Try the walls around the spot.
        double dx = px - PLAYER_SCREEN_X;
        double dy = py - PLAYER_SCREEN_Y;
        if (std::abs(dx) > 0.02 && try_dig_facing(env, context, dx > 0 ? RIGHT : LEFT)){
            return true;
        }
        if (dy < 0.02 && try_dig_facing(env, context, UP)){
            return true;
        }
        //  Within about a tile: walk right in against the wall on the
        //  spot's side (a beam or corner can hold the player a step off it)
        //  and press A facing it. A side-wall sparkle shows about a tile
        //  above where the player has to stand, so try this row, a tile
        //  down and a tile up.
        //  Only once a wall has stopped us: in open floor there's nothing
        //  to walk in against.
        //  (Side walls only: under a spot in the wall above, sliding along
        //  that wall has already been tried, and walking sideways here
        //  would only lose the spot.)
        if (blocked_x && std::abs(dx) < 0.12 && std::abs(dy) < 0.15){
            env.log("Close to the spot. Walking in against the wall and trying again.");
            JoystickPosition side = dx > 0 ? RIGHT : LEFT;
            JoystickPosition away = dx > 0 ? LEFT : RIGHT;
            const Milliseconds TILE = 350ms;
            //  This row.
            pbf_move_left_joystick(context, side, 800ms, 150ms);
            if (try_dig_facing(env, context, side) || try_dig_facing(env, context, UP)){
                return true;
            }
            if (g_trip_over){
                return false;
            }
            //  A tile down.
            pbf_move_left_joystick(context, away, 150ms, 100ms);
            pbf_move_left_joystick(context, DOWN, TILE, 150ms);
            pbf_move_left_joystick(context, side, 800ms, 150ms);
            if (try_dig_facing(env, context, side)){
                return true;
            }
            if (g_trip_over){
                return false;
            }
            //  A tile up from where we started.
            pbf_move_left_joystick(context, away, 150ms, 100ms);
            pbf_move_left_joystick(context, UP, 2 * TILE, 150ms);
            pbf_move_left_joystick(context, side, 800ms, 150ms);
            if (try_dig_facing(env, context, side) || try_dig_facing(env, context, UP)){
                return true;
            }
            if (g_trip_over){
                return false;
            }
            //  In an inside corner the spot can be the top-wall tile one
            //  step out from the side wall: stand under it and face up.
            pbf_move_left_joystick(context, UP, 300ms, 150ms);
            pbf_move_left_joystick(context, away, 250ms, 150ms);
            if (try_dig_facing(env, context, UP)){
                return true;
            }
            if (g_trip_over){
                return false;
            }
            save_dig_picture(env, context, "close-but-no-dig");
        }
        if (round + 1 < rounds){
            //  Closer now, so a fresh ping shows the spot more exactly.
            env.log("Couldn't dig at the pinged spot. Pinging again from here.", COLOR_ORANGE);
            context.wait_for(std::chrono::milliseconds(1500));   //  R recharges.
            continue;
        }
        env.log("Couldn't dig at the pinged spot.", COLOR_ORANGE);
        return false;
    }
    return false;
}

bool MysteriousShardFarmer::navigate(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    env.log("Walking to the dig spots on the minimap.");

    //  The minimap's tunnels are only a sketch of the real corridors, so
    //  walking straight at the next point can run into a wall. Walk along one
    //  axis at a time, and when the marker stops moving, first try digging
    //  (if the spot is close), then step sideways around the obstacle.

    std::vector<MinimapPoint> skip;
    std::vector<MinimapPoint> history;
    size_t unreadable = 0;
    size_t empty_scans = 0;
    size_t escapes = 0;
    bool tried_here = false;
    MinimapPoint last_target{-100, -100};
    int last_route_length = 1000;
    bool have_heading = false;
    MinimapPoint heading;
    size_t heading_missing = 0;
    std::vector<MinimapPoint> previous_spots;
    bool ever_read = false;
    //  Spots given up on since the last dig. Going up and coming back down
    //  takes about 30 s and brings fresh spots, while a hard spot costs
    //  about a minute, so after two failures in a row start a new trip.
    size_t failures_in_a_row = 0;
    const size_t MAX_FAILURES_IN_A_ROW = 2;
    //  How far the minimap has scrolled since arrival, to name a dig spot by
    //  where it showed when the trip began.
    int origin_x = 0;
    int origin_y = 0;
    auto note_failure = [&](const MinimapPoint& target, int weight){
        SpotRecord& record = spot_record(target.x - origin_x, target.y - origin_y);
        bool was_bad = record.digs == 0 && record.failures >= SPOT_MAX_FAILURES;
        record.failures += weight;
        if (!was_bad && record.digs == 0 && record.failures >= SPOT_MAX_FAILURES){
            env.log(
                "The dig spot that shows at (" + std::to_string(record.x) + ", " + std::to_string(record.y) +
                ") on arrival keeps failing. Leaving it out from now on.", COLOR_ORANGE
            );
        }
    };
    auto note_dig = [&](const MinimapPoint& target){
        spot_record(target.x - origin_x, target.y - origin_y).digs++;
    };
    //  True once the player has left the tunnels and the trip has to end.
    auto trip_over = [&](const MinimapPoint& target){
        if (!g_trip_over){
            return false;
        }
        if (g_hideaway){
            //  Going for this spot led into the hideaway. Never again.
            note_failure(target, SPOT_MAX_FAILURES);
        }
        return true;
    };

    auto skip_target = [&](const MinimapPoint& target){
        skip.push_back(target);
        have_heading = false;
        history.clear();
        escapes = 0;
        tried_here = false;
    };

    for (size_t move = 0; move < MAP_MOVES; move++){
        if (g_trip_over){
            return true;
        }
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame){
            continue;
        }
        if (UndergroundTemplates::instance().is_dig_screen(*frame.frame)){
            env.log("Dig screen detected.", COLOR_BLUE);
            read_item_count(env, context);
            dig_site(env, context);
            if (have_heading){
                note_dig(heading);
            }
            failures_in_a_row = 0;
            history.clear();
            continue;
        }
        //  The minimap only means something while the player is walking in
        //  the tunnels.
        if (!in_tunnels(*frame.frame)){
            if (!sort_out(env, context)){
                if (g_hideaway && have_heading){
                    //  Walking to this spot led into the hideaway.
                    note_failure(heading, SPOT_MAX_FAILURES);
                }
                return true;
            }
            continue;
        }
        MinimapReading map = read_minimap(*frame.frame, skip, have_heading ? &heading : nullptr);

        //  The minimap scrolls as the player walks. Follow the diamonds from
        //  the last frame and move the skipped spots along with them.
        {
            int sum_x = 0, sum_y = 0, matches = 0;
            for (const MinimapPoint& spot : map.dig_spots){
                for (const MinimapPoint& old : previous_spots){
                    if (std::abs(spot.x - old.x) <= 5 && std::abs(spot.y - old.y) <= 5){
                        sum_x += spot.x - old.x;
                        sum_y += spot.y - old.y;
                        matches++;
                        break;
                    }
                }
            }
            if (matches > 0){
                int shift_x = (int)std::lround((double)sum_x / matches);
                int shift_y = (int)std::lround((double)sum_y / matches);
                for (MinimapPoint& point : skip){
                    point.x += shift_x;
                    point.y += shift_y;
                }
                origin_x += shift_x;
                origin_y += shift_y;
                //  Keep following the spot we were heading to, so the
                //  count of failed tries isn't reset just because it moved.
                last_target.x += shift_x;
                last_target.y += shift_y;
            }
            if (!map.dig_spots.empty()){
                previous_spots = map.dig_spots;
            }
        }

        //  Leave out the spots that couldn't be dug on earlier trips.
        {
            bool left_out = false;
            for (const MinimapPoint& spot : map.dig_spots){
                if (spot_is_bad(spot.x - origin_x, spot.y - origin_y)){
                    env.log(
                        "Leaving out the dig spot at (" + std::to_string(spot.x) + ", " + std::to_string(spot.y) +
                        "): it couldn't be dug on earlier trips.", COLOR_ORANGE
                    );
                    skip.push_back(spot);
                    left_out = true;
                }
            }
            if (left_out){
                map = read_minimap(*frame.frame, skip, have_heading ? &heading : nullptr);
            }
        }
        env.log("Minimap: " + map.to_str());

        if (!map.player_found){
            //  The marker can blink or be covered by a diamond for a moment.
            //  Wait it out, clear any text box, and nudge the player before
            //  giving up on the map.
            unreadable++;
            //  Standing on a diamond hides the marker: we've arrived.
            if (unreadable >= 2 && last_route_length <= 8){
                env.log("Marker hidden next to a dig spot. Pinging for the wall.", COLOR_BLUE);
                bool failed = !dig_at_ping(env, context) && !try_dig_here(env, context);
                if (failed){
                    env.log("Nothing to dig here. Skipping this spot.", COLOR_ORANGE);
                }
                skip_target(last_target);
                if (failed && ++failures_in_a_row >= MAX_FAILURES_IN_A_ROW){
                    env.log("Two spots in a row couldn't be dug. Going up for fresh ones.", COLOR_ORANGE);
                    return true;
                }
                last_route_length = 1000;
                unreadable = 0;
                continue;
            }
            if (unreadable >= 20){
                return ever_read;
            }
            if (unreadable % 5 == 0){
                pbf_mash_button(context, BUTTON_B, 1000ms);
                pbf_move_left_joystick(context, {0, +1}, 150ms, 300ms);
            }else{
                pbf_wait(context, 300ms);
            }
            continue;
        }
        unreadable = 0;
        ever_read = true;

        if (map.dig_spots.empty() || !map.has_route){
            //  R scans for dig spots.
            empty_scans++;
            if (empty_scans > 3){
                env.log("No dig spots left within reach.");
                return true;
            }
            pbf_press_button(context, BUTTON_R, 100ms, 1500ms);
            continue;
        }
        empty_scans = 0;

        //  The diamonds pulse, so the one we're heading to can drop out of a
        //  frame or two. Wait for it rather than turning around.
        if (have_heading &&
            (std::abs(map.target.x - heading.x) > 8 || std::abs(map.target.y - heading.y) > 8)
        ){
            heading_missing++;
            if (heading_missing < 4){
                pbf_wait(context, 200ms);
                continue;
            }
            if (last_route_length <= PING_RANGE + 3){
                //  The player marker covers a diamond it stands on, so the
                //  spot we were right next to drops off the map: we're there.
                env.log("The dig spot we were next to is under the marker. We're there.", COLOR_BLUE);
                map.target = heading;
                map.route_length = 0;
            }else{
                env.log("Lost the dig spot we were heading to. Picking another.", COLOR_ORANGE);
            }
        }
        heading_missing = 0;
        last_route_length = map.route_length;
        have_heading = true;
        heading = map.target;

        //  The diamond's centre jitters by a pixel or two between frames.
        //  Only walk a long straight stretch towards a spot seen on an
        //  earlier look too, so a spot that flickers on the map can't send
        //  the player 3 s one way and then 3 s back.
        bool new_target = std::abs(map.target.x - last_target.x) > 10 || std::abs(map.target.y - last_target.y) > 10;
        if (new_target){
            history.clear();
            escapes = 0;
            tried_here = false;
            last_target = map.target;
        }

        //  R finds the exact spot from a little way off.
        if (map.route_length <= PING_RANGE){
            env.log("At a dig spot. Pinging for the wall.", COLOR_BLUE);
            bool dug = dig_at_ping(env, context, 3);
            if (!dug && !g_spot_behind_wall && !g_trip_over){
                dug = try_dig_here(env, context) ||
                    sweep_wall(env, context, map.target.x - map.player.x, map.target.y - map.player.y);
            }
            if (trip_over(map.target)){
                return true;
            }
            if (dug){
                note_dig(map.target);
                failures_in_a_row = 0;
            }else{
                env.log("Nothing to dig here. Skipping this spot.", COLOR_ORANGE);
                note_failure(map.target, 1);
            }
            skip_target(map.target);
            if (!dug && ++failures_in_a_row >= MAX_FAILURES_IN_A_ROW){
                env.log("Two spots in a row couldn't be dug. Going up for fresh ones.", COLOR_ORANGE);
                return true;
            }
            continue;
        }

        //  Stuck: the route hasn't got 2 px shorter over the last 4 moves.
        history.push_back(MinimapPoint{map.route_length, 0});
        bool stuck = false;
        if (history.size() >= 5){
            stuck = history[history.size() - 5].x - map.route_length < 2;
        }

        double dx = map.waypoint.x - map.player.x;
        double dy = map.waypoint.y - map.player.y;

        if (stuck){
            if (!tried_here && map.route_length <= 25){
                env.log("Blocked near a dig spot. Trying to dig here.", COLOR_BLUE);
                tried_here = true;
                bool dug = dig_at_ping(env, context) || try_dig_here(env, context);
                if (trip_over(map.target)){
                    return true;
                }
                if (dug){
                    note_dig(map.target);
                    failures_in_a_row = 0;
                    skip_target(map.target);
                    continue;
                }
            }
            escapes++;
            if (escapes > 3){
                env.log("Can't get to this dig spot. Skipping it.", COLOR_ORANGE);
                note_failure(map.target, 1);
                skip_target(map.target);
                if (++failures_in_a_row >= MAX_FAILURES_IN_A_ROW){
                    env.log("Two spots in a row couldn't be dug. Going up for fresh ones.", COLOR_ORANGE);
                    return true;
                }
                continue;
            }
            //  Step sideways, then try the way forward again. Two tries on
            //  one side, two further on the other, then back to the first.
            bool first_side = escapes <= 2 || escapes >= 5;
            JoystickPosition side = std::abs(dx) >= std::abs(dy)
                ? JoystickPosition{0, first_side ? -1.0 : +1.0}
                : JoystickPosition{first_side ? +1.0 : -1.0, 0};
            Milliseconds side_time = Milliseconds(400 + 300 * escapes);
            env.log("Blocked. Stepping sideways for " + std::to_string(side_time.count()) + " ms.", COLOR_ORANGE);
            pbf_move_left_joystick(context, side, side_time, 0ms);
            history.clear();
        }

        //  Walk along the larger axis toward the next point on the route.
        JoystickPosition direction = std::abs(dx) >= std::abs(dy)
            ? JoystickPosition{dx > 0 ? +1.0 : -1.0, 0}
            : JoystickPosition{0, dy > 0 ? -1.0 : +1.0};
        if (dx == 0 && dy == 0){
            continue;
        }
        //  Walk the whole straight stretch in one go, timed from the walking
        //  speed on the map, stopping a few pixels short so the next look can
        //  correct. Then the minimap is read again as before.
        Milliseconds walk = 300ms;
        if (!stuck && !new_target){
            double leg_dx = map.leg_end.x - map.player.x;
            double leg_dy = map.leg_end.y - map.player.y;
            bool same_way = std::abs(dx) >= std::abs(dy)
                ? (leg_dx > 0) == (dx > 0) && std::abs(leg_dx) >= std::abs(leg_dy)
                : (leg_dy > 0) == (dy > 0) && std::abs(leg_dy) >= std::abs(leg_dx);
            //  Stop short of where pinging starts (PING_RANGE).
            int pixels = std::min(map.leg_length - 3, map.route_length - PING_RANGE - 1);
            if (same_way && pixels > 1){
                double ms = 1000.0 * pixels / MINIMAP_PIXELS_PER_SECOND;
                walk = Milliseconds((int64_t)std::clamp(ms, 300.0, 3000.0));
            }
        }
        if (walk > 300ms){
            env.log("Walking straight for " + std::to_string(walk.count()) + " ms.");
        }
        pbf_move_left_joystick(context, direction, walk, 0ms);
    }
    return true;
}



//  Digging

void MysteriousShardFarmer::move_to(ProControllerContext& context, Run& run, int col, int row){
    col = std::max(0, std::min(col, DIG_COLUMNS - 1));
    row = std::max(0, std::min(row, DIG_ROWS - 1));
    for (; run.col < col; run.col++){
        pbf_press_dpad(context, DPAD_RIGHT, 100ms, 100ms);
    }
    for (; run.col > col; run.col--){
        pbf_press_dpad(context, DPAD_LEFT, 100ms, 100ms);
    }
    for (; run.row < row; run.row++){
        pbf_press_dpad(context, DPAD_DOWN, 100ms, 100ms);
    }
    for (; run.row > row; run.row--){
        pbf_press_dpad(context, DPAD_UP, 100ms, 100ms);
    }
}

DigCellReading MysteriousShardFarmer::read_cell(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run){
    //  Let the strike animation finish.
    pbf_wait(context, 500ms);
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    DigCellReading reading;
    if (!frame){
        return reading;
    }
    if (UndergroundTemplates::is_dialog_shown(*frame.frame)){
        run.wall_done = true;
        return reading;
    }
    reading = UndergroundTemplates::instance().read_cell(*frame.frame, run.col, run.row);
    env.log(
        "Cell (" + std::to_string(run.col + 1) + ", " + std::to_string(run.row + 1) + "): " + reading.to_str()
    );
    return reading;
}

//  The reading's best match is a wall layer (rock, stone or soil), even
//  though item colour made it "unknown".
static bool still_covered(const DigCellReading& reading){
    const std::string& name = reading.best_name;
    return name.rfind("iwa", 0) == 0 || name.rfind("isi", 0) == 0 || name.rfind("tuti", 0) == 0;
}

//  Item pixels: strongly coloured, not the brown/beige of the wall layers
//  (gold is fine), not the orange probe cursor.
static bool is_item_pixel(uint32_t pixel){
    int r = (pixel >> 16) & 0xff;
    int g = (pixel >> 8) & 0xff;
    int b = pixel & 0xff;
    if (r > 150 && b < 40 && g < 110){
        return false;   //  Cursor.
    }
    int hi = std::max(r, std::max(g, b));
    int lo = std::min(r, std::min(g, b));
    if (hi < 90 || hi == 0){
        return false;
    }
    double sat = (double)(hi - lo) / hi;
    if (sat < 0.45){
        return false;
    }
    double d = hi - lo;
    double hue;
    if (hi == r){
        hue = 60 * std::fmod((g - b) / d, 6.0);
    }else if (hi == g){
        hue = 60 * ((b - r) / d + 2);
    }else{
        hue = 60 * ((r - g) / d + 4);
    }
    if (hue < 0){
        hue += 360;
    }
    if (hue >= 15 && hue <= 62 && !(sat >= 0.75 && hi >= 153)){
        return false;   //  Soil, sand, dug earth.
    }
    return true;
}

//  Share of item pixels along each side of a cell (left, right, top, bottom),
//  in a strip just inside the side, over its middle half. An item that
//  goes on into the next cell shows along that side.
struct CellEdges{
    double side[4] = {0, 0, 0, 0};
    double centre = 0;
    double white = 0;   //  Near-white pixels in the middle: pale items, not bedrock.
};
static CellEdges cell_edges(const ImageViewRGB32& frame, int col, int row){
    CellEdges ret;
    double sx = frame.width() / 1280.0;
    double sy = frame.height() / 720.0;
    double x0 = DIG_WALL_LEFT + DIG_CELL_SIZE * col;
    double y0 = DIG_WALL_TOP + DIG_CELL_SIZE * row;
    double w = DIG_CELL_SIZE;
    auto at = [&](double x, double y){
        size_t px = std::min((size_t)(x * sx), frame.width() - 1);
        size_t py = std::min((size_t)(y * sy), frame.height() - 1);
        return is_item_pixel(frame.pixel(px, py));
    };
    for (int side = 0; side < 4; side++){
        size_t hit = 0;
        size_t total = 0;
        for (int t = (int)(w * 0.25); t < (int)(w * 0.75); t++){
            for (int d = 1; d < 7; d++){
                double x = 0, y = 0;
                switch (side){
                case 0: x = x0 + d;         y = y0 + t; break;
                case 1: x = x0 + w - 1 - d; y = y0 + t; break;
                case 2: x = x0 + t;         y = y0 + d; break;
                default: x = x0 + t;        y = y0 + w - 1 - d; break;
                }
                total++;
                hit += at(x, y);
            }
        }
        ret.side[side] = total ? (double)hit / total : 0;
    }
    size_t hit = 0;
    size_t total = 0;
    for (int y = (int)(w * 0.25); y < (int)(w * 0.75); y += 2){
        for (int x = (int)(w * 0.25); x < (int)(w * 0.75); x += 2){
            total++;
            hit += at(x0 + x, y0 + y);
        }
    }
    ret.centre = total ? (double)hit / total : 0;
    size_t white = 0;
    for (int y = (int)(w * 0.25); y < (int)(w * 0.75); y += 2){
        for (int x = (int)(w * 0.25); x < (int)(w * 0.75); x += 2){
            size_t px = std::min((size_t)((x0 + x) * sx), frame.width() - 1);
            size_t py = std::min((size_t)((y0 + y) * sy), frame.height() - 1);
            uint32_t pixel = frame.pixel(px, py);
            int lo = std::min((int)((pixel >> 16) & 0xff), std::min((int)((pixel >> 8) & 0xff), (int)(pixel & 0xff)));
            white += lo >= 190;
        }
    }
    ret.white = total ? (double)white / total : 0;
    return ret;
}
const double ITEM_EDGE_MIN = 0.30;      //  Item cells 0.41 up, others 0.17 at most.
const double ITEM_CENTRE_MIN = 0.20;
const double ITEM_WHITE_MIN = 0.20;

static double cell_item_share(SingleSwitchProgramEnvironment& env, ProControllerContext& context, int col, int row){
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame){
        return 0;
    }
    return cell_edges(*frame.frame, col, row).centre;
}

DigCellReading MysteriousShardFarmer::dig_cell(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run){
    //  Look at the cell after its strikes, so a cell that is already
    //  uncovered isn't struck again. Every strike wears the wall down, and
    //  the probe pattern alone used to take over half of it.
    DigCellReading reading;
    size_t extra = 0;   //  Strikes on a cell that shows an item but may still be covered.
    for (size_t strikes = 0; strikes < 6; strikes++){
        reading = read_cell(env, context, run);
        if (run.wall_done){
            return reading;
        }
        //  Covered cells match their layer at 0.89 or more. After a strike,
        //  a weak "soil" or "stone" match is something uncovered that only
        //  looks like soil, such as a gold stone box: striking it again
        //  does nothing but wear the wall down.
        if (strikes > 0 && reading.is_wall() && reading.best_score < 0.80){
            env.log("Weak " + std::string(dig_cell_kind_name(reading.kind)) + " match after a strike: something uncovered. Not striking again.");
            reading.kind = DigCellKind::UNKNOWN;
            reading.best_name = "uncovered, looked like " + reading.best_name;
            return reading;
        }
        bool strike = reading.hits() > 0;
        if (!strike && reading.kind == DigCellKind::UNKNOWN){
            if (strikes == 0){
                //  Couldn't read the untouched cell (the hammer icon can
                //  cover it). One strike, then look again, unless an item
                //  already shows there.
                strike = cell_item_share(env, context, run.col, run.row) < ITEM_CENTRE_MIN;
            }else if (extra == 0 && still_covered(reading)){
                //  Part of an item shows, but the best match is still a
                //  wall layer. One more strike at most.
                strike = true;
                extra++;
            }
        }
        if (!strike){
            return reading;
        }
        //  The untouched cell's layer says how many strikes clear it: soil
        //  (gravel) 1, stone (dotted grey) 2, rock (solid) 3. After that,
        //  one strike at a time.
        size_t hits = strikes == 0 ? std::max<size_t>(reading.hits(), 1) : 1;
        for (size_t c = 0; c < hits; c++){
            pbf_press_button(context, BUTTON_A, 200ms, 100ms);
            g_wall_used += 1;
        }
        ui_detail(wall_text());
        strikes += hits - 1;
    }
    return read_cell(env, context, run);
}

void MysteriousShardFarmer::dig_shard(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run,
    const char* label, int left, int top, int size
){
    if (left < 0 || top < 0 || left + size > DIG_COLUMNS || top + size > DIG_ROWS){
        env.log(std::string(label) + " would sit outside the wall. Treating it as a misread.", COLOR_ORANGE);
        return;
    }
    env.log(
        "Digging out a " + std::string(label) + " at column " + std::to_string(left + 1) +
        ", row " + std::to_string(top + 1) + ".",
        COLOR_BLUE
    );

    //  Snake through the shard's cells. One "red item" read isn't enough to
    //  give up: the cursor's edges can tip a real shard's cell over. Only
    //  give up when red reads outnumber shard reads, twice or more. The
    //  probe that found the shard counts as one shard read.
    size_t passes = 0;
    size_t rejects = 0;
    std::vector<std::pair<int, int>> unclear;
    for (int r = 0; r < size && !run.wall_done; r++){
        for (int i = 0; i < size && !run.wall_done; i++){
            int c = (r % 2 == 0) ? i : size - 1 - i;
            move_to(context, run, left + c, top + r);
            DigCellReading reading = dig_cell(env, context, run);
            if (reading.best_name.find("red item") != std::string::npos){
                rejects++;
                if (rejects >= 2 && rejects > passes + 1){
                    env.log("That's a red item, not a Mysterious Shard. Leaving it.", COLOR_ORANGE);
                    return;
                }
                env.log("One cell looks red. Carrying on with the shard.", COLOR_ORANGE);
            }else if (reading.kind == DigCellKind::SHARD_L || reading.kind == DigCellKind::SHARD_S){
                passes++;
            }else if (reading.is_wall() || (reading.kind == DigCellKind::UNKNOWN && still_covered(reading))){
                //  Only cells that still look covered. An uncovered cell
                //  that just doesn't read as shard isn't struck again.
                unclear.emplace_back(left + c, top + r);
            }
        }
    }

    //  Go back to the cells that didn't read as shard yet. They are usually
    //  still partly covered, and the shard only comes out when every cell
    //  is clear. Two more strikes each at most, before anything else.
    for (size_t round = 0; round < 2 && !unclear.empty() && !run.wall_done; round++){
        env.log(
            std::to_string(unclear.size()) + " cell(s) of the shard still covered. Striking them again.",
            COLOR_BLUE
        );
        std::vector<std::pair<int, int>> still;
        for (const std::pair<int, int>& cell : unclear){
            if (run.wall_done){
                break;
            }
            move_to(context, run, cell.first, cell.second);
            pbf_press_button(context, BUTTON_A, 200ms, 100ms);
            g_wall_used += 1;
            DigCellReading reading = read_cell(env, context, run);
            if (reading.is_wall() || (reading.kind == DigCellKind::UNKNOWN && still_covered(reading))){
                still.push_back(cell);
            }
        }
        unclear = std::move(still);
    }
}

static void save_dig_picture(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, const std::string& tag
);

//  After a strike: if the dig screen has gone (the wall is shaking and
//  falling in), stop pressing A, so no result text gets skipped, and wait
//  for the first text box. Returns true when the wall is over.
static bool wall_ending(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame){
        return false;
    }
    if (UndergroundTemplates::is_dialog_shown(*frame.frame)){
        env.log("The wall is over. Stopped pressing A to read the results.");
        return true;
    }
    if (UndergroundTemplates::instance().is_dig_screen(*frame.frame)){
        return false;
    }
    for (size_t c = 0; c < 40; c++){
        if (UndergroundTemplates::is_dialog_shown(*frame.frame)){
            env.log("The wall is over. Stopped pressing A to read the results.");
            return true;
        }
        if (UndergroundTemplates::instance().is_dig_screen(*frame.frame)){
            return false;   //  Only the strike's flash.
        }
        context.wait_for(std::chrono::milliseconds(150));
        frame = env.console.video().snapshot();
        if (!frame){
            return false;
        }
    }
    return false;
}

void MysteriousShardFarmer::hammer_until_done(SingleSwitchProgramEnvironment& env, ProControllerContext& context, Run& run){
    ui_phase("Hammering until the wall gives out");
    if (run.wall_done){
        return;
    }
    env.log("Hammering until the wall gives out.");
    //  R switches to the hammer.
    pbf_press_button(context, BUTTON_R, 200ms, 100ms);

    move_to(context, run, DIG_COLUMNS - 1, 0);
    //  Keep looks at the wall from before the strikes, so the picture of the
    //  finished wall is from before it collapses. The look just before the
    //  final strike can already be dark, so keep the one before that, and
    //  only frames where the dig screen is clearly showing.
    VideoSnapshot last_wall;
    VideoSnapshot newest_wall;
    for (size_t c = 0; c < 40 && !run.wall_done; c++){
        context.wait_for_all_requests();
        VideoSnapshot now = env.console.video().snapshot();
        if (now && UndergroundTemplates::instance().is_dig_screen(*now.frame)){
            last_wall = std::move(newest_wall);
            newest_wall = std::move(now);
        }
        //  A hammer strike breaks the 3x3 round the cursor: never next to
        //  a find.
        bool near_find = false;
        for (const auto& cell : g_find_cells){
            near_find |= std::abs(cell.first - run.col) <= 1 && std::abs(cell.second - run.row) <= 1;
        }
        if (!near_find){
            pbf_press_button(context, BUTTON_A, 100ms, 100ms);
            g_wall_used += 2;
            ui_detail(wall_text());
            if (wall_ending(env, context)){
                run.wall_done = true;
                break;
            }
        }
        int col = run.col - 1;
        int row = run.row;
        if (col < 0){
            col = DIG_COLUMNS - 1;
            row = (row + 3) % DIG_ROWS;
        }
        move_to(context, run, col, row);
        if (dialog_shown(env, context)){
            run.wall_done = true;
        }
    }
    if (last_wall){
        const std::string folder = dig_folder();
        std::string name = folder + "/" + now_to_filestring() + "-end.png";
        last_wall.frame->save(name);
        env.log("Saved " + name);
    }
}

//  Keep a picture of every find (and of each finished wall) so items can be
//  told apart later.
//  The crack across the top of the dig screen grows from the right with
//  every strike; the wall collapses when it reaches the top-left corner.
//  Returns the share of the wall's strength left (1 = untouched), or -1.
static double wall_left(const ImageViewRGB32& frame){
    const double CRACK_START = 0.854;     //  Right end of the crack, share of the width.
    const double BAND_HEIGHT = 0.11;      //  The strip above the wall.
    size_t width = frame.width();
    size_t height = frame.height();
    if (width == 0 || height == 0){
        return -1;
    }
    size_t right = (size_t)(width * CRACK_START);
    size_t band = (size_t)(height * BAND_HEIGHT);
    for (size_t x = 0; x < right; x++){
        size_t dark = 0;
        for (size_t y = 0; y < band; y++){
            uint32_t pixel = frame.pixel(x, y);
            int sum = ((pixel >> 16) & 0xff) + ((pixel >> 8) & 0xff) + (pixel & 0xff);
            if (sum < 150){
                dark++;
            }
        }
        if (dark >= 3){
            return (double)x / right;
        }
    }
    return 1;
}

static void save_dig_picture(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context, const std::string& tag
){
    context.wait_for_all_requests();
    VideoSnapshot frame = env.console.video().snapshot();
    if (!frame){
        return;
    }
    if (tag == "pattern-done" || tag == "finds-dug" || tag == "picked"){
        double left = wall_left(*frame.frame);
        env.log(
            "Wall strength left: about " + std::to_string((int)std::lround(left * 100)) +
            "% by the crack. Strikes used " + std::to_string(g_wall_used) + " of " +
            std::to_string(WALL_STRENGTH) + " (pick 1, hammer 2)."
        );
    }
    const std::string folder = dig_folder();
    std::string name = folder + "/" + now_to_filestring() + "-" + tag + ".png";
    frame.frame->save(name);
    env.log("Saved " + name);
}

//  Items found this run, by name, in the order first found.
static std::vector<std::pair<std::string, uint64_t>> g_items;

//  "you got a mysterious shard s!" -> "Mysterious Shard S". Empty when the
//  line doesn't name an item.
static std::string item_from_line(const std::string& line){
    const char* STARTS[] = {"you obtained an ", "you obtained a ", "you got an ", "you got a "};
    for (const char* start : STARTS){
        size_t pos = line.find(start);
        if (pos == std::string::npos){
            continue;
        }
        std::string name = line.substr(pos + std::strlen(start));
        while (!name.empty() && !std::isalnum((unsigned char)name.back())){
            name.pop_back();
        }
        bool word_start = true;
        for (char& ch : name){
            if (word_start){
                ch = (char)std::toupper((unsigned char)ch);
            }
            word_start = ch == ' ';
        }
        return name;
    }
    return "";
}

//  Shards, slates, trips and items on the strip.
static void update_overlay(
    SingleSwitchProgramEnvironment& env,
    uint64_t shards_s, uint64_t shards_l, uint64_t slates, uint64_t target
){
    if (g_ui == nullptr){
        return;
    }
    MysteriousShardFarmer_Descriptor::Stats& stats = env.current_stats<MysteriousShardFarmer_Descriptor::Stats>();
    g_ui->shards.set_text(
        "Slates: " + std::to_string(slates) + " / " + std::to_string(target) +
        "   Shard S " + std::to_string(shards_s) + "  L " + std::to_string(shards_l),
        COLOR_CYAN
    );
    g_ui->counts.set_text(
        "Trips " + std::to_string(stats.m_trips.load()) + "   Digs " + std::to_string(stats.m_digs.load()) +
        "   Statues " + std::to_string(stats.m_statues.load())
    );
    if (g_items.empty()){
        g_ui->items.set_text("Items: none yet");
        g_ui->items_more.set_text("");
        return;
    }
    std::vector<std::pair<std::string, uint64_t>> sorted = g_items;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& x, const auto& y){
        return x.second > y.second;
    });
    std::string lines[2];
    for (size_t c = 0; c < sorted.size() && c < 6; c++){
        std::string& line = lines[c / 3];
        if (!line.empty()){
            line += ", ";
        }
        line += sorted[c].first + " " + std::to_string(sorted[c].second);
    }
    if (sorted.size() > 6){
        lines[1] += ", +" + std::to_string(sorted.size() - 6) + " more";
    }
    g_ui->items.set_text(lines[0]);
    g_ui->items_more.set_text(lines[1]);
}

void MysteriousShardFarmer::read_results(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ui_phase("Reading what was found");
    MysteriousShardFarmer_Descriptor::Stats& stats = env.current_stats<MysteriousShardFarmer_Descriptor::Stats>();
    env.log("Reading the results.");

    //  Page through every text box until none has shown for a while.
    size_t quiet = 0;
    for (size_t c = 0; c < 30 && quiet < 6; c++){
        pbf_wait(context, 1000ms);
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame || !UndergroundTemplates::is_dialog_shown(*frame.frame)){
            quiet++;
            continue;
        }
        quiet = 0;

        //  Read the message once it has finished printing. Half a message
        //  ("you got a") can't be counted.
        frame = wait_for_text(env, context, std::move(frame));
        if (!frame){
            continue;
        }
        std::string line = read_text_box(*frame.frame);
        env.log("Text box: " + line);
        save_dig_picture(env, context, "result");

        size_t pos = line.find("shard");
        //  Only Mysterious Shards count: not red, blue, yellow or green ones.
        bool mysterious = line.find("myster") != std::string::npos || line.find("ysterious") != std::string::npos;
        if (pos != std::string::npos && mysterious){
            size_t i = pos + 5;
            while (i < line.size() && line[i] == ' '){
                i++;
            }
            char size = i < line.size() ? line[i] : ' ';
            if (size == 'l' || size == '1' || size == 'i'){
                env.log("Got a Mysterious Shard L!", COLOR_BLUE);
                m_shards_l++;
                stats.m_shard_l++;
            }else if (size == 's' || size == '5'){
                env.log("Got a Mysterious Shard S.", COLOR_BLUE);
                m_shards_s++;
                stats.m_shard_s++;
            }
        }
        if (line.find("statue") != std::string::npos){
            stats.m_statues++;
        }
        std::string item = item_from_line(line);
        if (!item.empty()){
            bool found = false;
            for (auto& entry : g_items){
                if (entry.first == item){
                    entry.second++;
                    found = true;
                }
            }
            if (!found){
                g_items.emplace_back(item, 1);
            }
        }
        env.update_stats();
        update_overlay(env, m_shards_s, m_shards_l, points(), TARGET_POINTS);

        pbf_press_button(context, BUTTON_A, 200ms, 300ms);
    }
}

//  Item shapes, from the dig pictures (item-shapes.md). '#' is an item
//  cell, '.' an empty cell in the shape's box; rows split by '/'.
struct ItemShape{
    const char* name;
    const char* mask;
};
const ItemShape ITEM_SHAPES[] = {
    {"2x2 sphere", "##/##"},                //  0  Spheres S, Mysterious Shard S, Hard Stone
    {"3x3 sphere", "###/###/###"},          //  1  Spheres L, Gorgeous box
    {"Heart Scale", "#./##"},               //  2
    {"Water Stone", ".##/###/##."},         //  3
    {"plus", ".#./###/.#."},                //  4  Revive, Star Piece, Blue Shard
    {"Red Shard", "###/##./###"},           //  5
    {"Green Shard", "####/###./##.."},      //  6
    {"Pretty box", "###/###"},              //  7
    {"Moon Stone", "#./##/##/.#"},          //  8
    {"Everstone", "####/####"},             //  9
};
struct ItemGuess{
    std::string colour;
    std::vector<int> shapes;
    std::string names() const{
        std::string ret;
        for (int s : shapes){
            if (!ret.empty()){
                ret += ", ";
            }
            ret += ITEM_SHAPES[s].name;
        }
        return ret;
    }
};
//  The colour of the item showing in a cell picks the items it can be.
static ItemGuess guess_item(const ImageViewRGB32& frame, int col, int row){
    double sx = frame.width() / 1280.0;
    double sy = frame.height() / 720.0;
    double x0 = DIG_WALL_LEFT + DIG_CELL_SIZE * col;
    double y0 = DIG_WALL_TOP + DIG_CELL_SIZE * row;
    double sum_r = 0, sum_g = 0, sum_b = 0;
    size_t coloured = 0, white = 0, total = 0;
    for (double y = 0.2; y < 0.8; y += 0.04){
        for (double x = 0.2; x < 0.8; x += 0.04){
            size_t px = std::min((size_t)((x0 + x * DIG_CELL_SIZE) * sx), frame.width() - 1);
            size_t py = std::min((size_t)((y0 + y * DIG_CELL_SIZE) * sy), frame.height() - 1);
            uint32_t pixel = frame.pixel(px, py);
            int r = (pixel >> 16) & 0xff, g = (pixel >> 8) & 0xff, b = pixel & 0xff;
            total++;
            if (std::min(r, std::min(g, b)) >= 190){
                white++;
            }else if (is_item_pixel(pixel)){
                coloured++;
                sum_r += r; sum_g += g; sum_b += b;
            }
        }
    }
    ItemGuess ret;
    if (total > 0 && white >= coloured && white * 5 >= total){
        ret.colour = "white";
        ret.shapes = {0, 2, 1, 9, 4};
        return ret;
    }
    if (coloured * 10 < total){
        ret.colour = "unclear";
        ret.shapes = {0, 1, 4, 7, 2, 3, 5, 9, 6, 8};
        return ret;
    }
    double r = sum_r / coloured, g = sum_g / coloured, b = sum_b / coloured;
    double hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b));
    double d = std::max(hi - lo, 1.0);
    double hue = hi == r ? 60 * std::fmod((g - b) / d, 6.0) : hi == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
    if (hue < 0){
        hue += 360;
    }
    if (hue >= 290 && hue < 335){
        //  Mysterious Shard magenta (230-255, 80, 185). Red Spheres sit
        //  nearer pure red (220, 35, 60).
        ret.colour = "pink";
        ret.shapes = {0, 1};
    }else if (hue >= 300 || hue < 15){
        if (r > 230 && g > 140){
            ret.colour = "salmon";
            ret.shapes = {5, 4};
        }else{
            ret.colour = "red";
            ret.shapes = {0, 1};
        }
    }else if (hue < 70){
        ret.colour = "gold/yellow";
        ret.shapes = {7, 4, 1};
    }else if (hue < 160){
        ret.colour = "green";
        ret.shapes = {0, 1, 6, 8};
    }else if (hue < 200){
        ret.colour = "cyan";
        ret.shapes = {0, 4, 1};
    }else if (hue < 235){
        ret.colour = "blue";
        ret.shapes = {0, 1};
    }else{
        ret.colour = "violet";
        ret.shapes = {3, 1};
    }
    return ret;
}
struct Placement{
    std::vector<std::pair<int, int>> cells;
};
//  Every place a guessed item could sit that covers the find and every
//  cell known to be item, and no cell known to be empty.
static std::vector<Placement> placements(
    const ItemGuess& guess, std::pair<int, int> find,
    const std::vector<std::pair<int, int>>& item, const std::vector<std::pair<int, int>>& empty
){
    std::vector<Placement> ret;
    for (int s : guess.shapes){
        std::vector<std::pair<int, int>> shape;
        int x = 0, y = 0;
        for (const char* c = ITEM_SHAPES[s].mask; *c; c++){
            if (*c == '/'){
                y++;
                x = 0;
                continue;
            }
            if (*c == '#'){
                shape.emplace_back(x, y);
            }
            x++;
        }
        for (const auto& anchor : shape){
            Placement p;
            bool fits = true;
            for (const auto& cell : shape){
                int col = find.first + cell.first - anchor.first;
                int row = find.second + cell.second - anchor.second;
                if (col < 0 || row < 0 || col >= DIG_COLUMNS || row >= DIG_ROWS){
                    fits = false;
                    break;
                }
                for (const auto& e : empty){
                    fits &= !(e.first == col && e.second == row);
                }
                p.cells.emplace_back(col, row);
            }
            for (const auto& i : item){
                bool in = false;
                for (const auto& cell : p.cells){
                    in |= cell == i;
                }
                fits &= in;
            }
            if (fits){
                ret.push_back(std::move(p));
            }
        }
    }
    return ret;
}

bool MysteriousShardFarmer::wanted(const std::string& colour) const{
    if (colour == "pink"){
        return DIG_PINK;
    }
    if (colour == "red"){
        return DIG_RED;
    }
    if (colour == "blue"){
        return DIG_BLUE;
    }
    if (colour == "green"){
        return DIG_GREEN;
    }
    if (colour == "white"){
        return DIG_WHITE;
    }
    if (colour == "cyan"){
        return DIG_CYAN;
    }
    if (colour == "violet"){
        return DIG_VIOLET;
    }
    if (colour == "gold/yellow"){
        return DIG_GOLD;
    }
    if (colour == "salmon"){
        return DIG_SALMON;
    }
    return DIG_OTHER;
}

void MysteriousShardFarmer::dig_site(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ui_phase("Digging: probing the wall");
    MysteriousShardFarmer_Descriptor::Stats& stats = env.current_stats<MysteriousShardFarmer_Descriptor::Stats>();
    stats.m_digs++;
    env.update_stats();

    Run run;
    g_wall_used = 0;
    g_find_cells.clear();
    ui_detail("Wall used 0 of " + std::to_string(WALL_STRENGTH));

    //  Park the cursor in the top-left corner of the 13x10 wall.
    for (int c = 0; c < DIG_COLUMNS; c++){
        pbf_press_dpad(context, DPAD_UP, 100ms, 100ms);
        pbf_press_dpad(context, DPAD_LEFT, 100ms, 100ms);
    }
    run.col = 0;
    run.row = 0;

    //  Columns 2, 5, 8, 11 and rows 2, 5, 8 (counting from 1), a column at a
    //  time from the top. Every 3x3 block of the wall holds one of these.
    //  Probe the whole pattern first and note any shard pieces; dig them
    //  out afterwards. Other items are left alone.
    struct Candidate{
        DigCellKind kind;
        int left;
        int top;
    };
    std::vector<Candidate> candidates;
    //  Pink tips go at the front of the finds, in the order seen. Red items
    //  and statue boxes go at the very end.
    size_t tip_finds = 0;
    std::vector<std::pair<int, int>> pink_cells;
    std::vector<std::pair<int, int>> red_finds;
    const int COLS[] = {1, 4, 7, 10};
    const int ROWS[] = {1, 4, 7};
    for (int col : COLS){
        for (int row : ROWS){
            if (run.wall_done){
                break;
            }
            move_to(context, run, col, row);
            DigCellReading reading = dig_cell(env, context, run);
            if (run.wall_done){
                break;
            }
            //  Green and blue sphere cells can match a shard piece's
            //  outline. Mysterious Shards are pink: anything else is an item.
            if (reading.kind == DigCellKind::SHARD_S || reading.kind == DigCellKind::SHARD_L){
                context.wait_for_all_requests();
                VideoSnapshot look = env.console.video().snapshot();
                if (look){
                    ItemGuess colour = guess_item(*look.frame, col, row);
                    if (colour.colour != "pink" && colour.colour != "red" && colour.colour != "salmon" &&
                        colour.colour != "white" && colour.colour != "unclear"
                    ){
                        env.log(
                            "Cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) + ") matched a shard piece but looks " +
                            colour.colour + ". Treating it as another item.", COLOR_ORANGE
                        );
                        reading.kind = DigCellKind::UNKNOWN;
                    }
                }
            }
            if (reading.kind == DigCellKind::UNKNOWN &&
                reading.best_name.find("magenta tip") != std::string::npos
            ){
                //  Probably the edge of a Mysterious Shard: dig round it
                //  before any other find.
                env.log(
                    "Pink tip at cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) +
                    "), probably a Mysterious Shard. Will dig around it first.", COLOR_BLUE
                );
                save_dig_picture(env, context, "tip-" + std::to_string(col + 1) + "-" + std::to_string(row + 1));
                //  Look next to it with the pick too: cheaper than the
                //  hammer, so a second shard on the same wall still gets dug.
                pink_cells.emplace_back(col, row);
                run.finds.insert(run.finds.begin() + tip_finds, std::make_pair(col, row));
                tip_finds++;
            }else if (reading.kind == DigCellKind::UNKNOWN &&
                reading.best_name.find("shard pink") != std::string::npos
            ){
                env.log(
                    "Shard pink at cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) +
                    "), maybe the corner of a Mysterious Shard. Will look next to it first.", COLOR_BLUE
                );
                save_dig_picture(env, context, "pink-" + std::to_string(col + 1) + "-" + std::to_string(row + 1));
                pink_cells.emplace_back(col, row);
                run.finds.insert(run.finds.begin() + tip_finds, std::make_pair(col, row));
                tip_finds++;
            }else if (reading.kind == DigCellKind::UNKNOWN &&
                reading.best_name.find("red item") != std::string::npos
            ){
                env.log("Red item or statue box at cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) + "). Will dig around it last.");
                save_dig_picture(env, context, "item-" + std::to_string(col + 1) + "-" + std::to_string(row + 1));
                red_finds.emplace_back(col, row);
            }else if (reading.kind == DigCellKind::UNKNOWN){
                env.log("Something at cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) + "). Will dig around it after the pattern.");
                save_dig_picture(env, context, "item-" + std::to_string(col + 1) + "-" + std::to_string(row + 1));
                //  Probe cells are 3 apart, so each find gets its own spot.
                run.finds.emplace_back(col, row);
            }
            Candidate candidate{reading.kind, 0, 0};
            if (reading.kind == DigCellKind::SHARD_L){
                //  Parts are numbered 1-9 in reading order.
                candidate.left = col - (reading.part - 1) % 3;
                candidate.top = row - (reading.part - 1) / 3;
            }else if (reading.kind == DigCellKind::SHARD_S){
                //  Parts are numbered 1-4 in reading order.
                candidate.left = col - (reading.part - 1) % 2;
                candidate.top = row - (reading.part - 1) / 2;
            }else{
                continue;
            }
            bool seen = false;
            for (const Candidate& c : candidates){
                if (c.kind == candidate.kind && std::abs(c.left - candidate.left) <= 1 && std::abs(c.top - candidate.top) <= 1){
                    seen = true;
                }
            }
            if (!seen){
                env.log(
                    "Shard piece at cell (" + std::to_string(col) + ", " + std::to_string(row) +
                    "). Will dig it out after the pattern.", COLOR_BLUE
                );
                candidates.push_back(candidate);
                save_dig_picture(env, context, "shard-" + std::to_string(col + 1) + "-" + std::to_string(row + 1));
            }
        }
    }

    //  A probe hole is read half a second after the last strike, and the
    //  dust can still hide a small pink tip then. Look at the holes again
    //  now that everything has settled.
    if (!run.wall_done){
        pbf_wait(context, 300ms);
        context.wait_for_all_requests();
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && !UndergroundTemplates::is_dialog_shown(*frame.frame)){
            for (int col : COLS){
                for (int row : ROWS){
                    bool known = false;
                    for (const std::pair<int, int>& find : run.finds){
                        known |= find.first == col && find.second == row;
                    }
                    for (const std::pair<int, int>& find : red_finds){
                        known |= find.first == col && find.second == row;
                    }
                    if (known){
                        continue;
                    }
                    DigCellReading reading = UndergroundTemplates::instance().read_cell(*frame.frame, col, row);
                    if (reading.kind != DigCellKind::UNKNOWN ||
                        reading.best_name.find("magenta tip") == std::string::npos
                    ){
                        continue;
                    }
                    env.log(
                        "Pink tip at cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) +
                        ") on a second look, probably a Mysterious Shard. Will dig around it first. " +
                        reading.to_str(), COLOR_BLUE
                    );
                    pink_cells.emplace_back(col, row);
                    run.finds.insert(run.finds.begin() + tip_finds, std::make_pair(col, row));
                    tip_finds++;
                }
            }
        }
    }

    run.finds.insert(run.finds.end(), red_finds.begin(), red_finds.end());
    save_dig_picture(env, context, "pattern-done");

    //  Look next to each shard-pink cell with the pick. A shard part there
    //  tells where the whole shard sits.
    for (const std::pair<int, int>& pink : pink_cells){
        bool found = false;
        const int AROUND[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        for (const auto& offset : AROUND){
            int col = pink.first + offset[0];
            int row = pink.second + offset[1];
            if (found || run.wall_done || col < 0 || row < 0 || col >= DIG_COLUMNS || row >= DIG_ROWS){
                continue;
            }
            move_to(context, run, col, row);
            DigCellReading reading = dig_cell(env, context, run);
            Candidate candidate{reading.kind, 0, 0};
            if (reading.kind == DigCellKind::SHARD_L){
                candidate.left = col - (reading.part - 1) % 3;
                candidate.top = row - (reading.part - 1) / 3;
            }else if (reading.kind == DigCellKind::SHARD_S){
                candidate.left = col - (reading.part - 1) % 2;
                candidate.top = row - (reading.part - 1) / 2;
            }else{
                continue;
            }
            found = true;
            bool seen = false;
            for (const Candidate& c : candidates){
                if (c.kind == candidate.kind && std::abs(c.left - candidate.left) <= 1 && std::abs(c.top - candidate.top) <= 1){
                    seen = true;
                }
            }
            if (!seen){
                env.log(
                    "Shard piece at cell (" + std::to_string(col + 1) + ", " + std::to_string(row + 1) +
                    "), next to the pink corner. Will dig it out.", COLOR_BLUE
                );
                candidates.push_back(candidate);
                save_dig_picture(env, context, "shard-" + std::to_string(col + 1) + "-" + std::to_string(row + 1));
            }
        }
        if (!found && !run.wall_done){
            env.log("No shard next to the pink at cell (" + std::to_string(pink.first + 1) + ", " + std::to_string(pink.second + 1) + ").");
        }
    }

    ui_phase("Digging: shards first");
    //  Large shards first: they're worth more.
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b){
        return a.kind == DigCellKind::SHARD_L && b.kind != DigCellKind::SHARD_L;
    });
    for (const Candidate& c : candidates){
        if (run.wall_done){
            break;
        }
        if (!DIG_PINK){
            env.log("Mysterious Shards aren't ticked. Leaving the shard in the wall.");
            break;
        }
        if (c.kind == DigCellKind::SHARD_L){
            dig_shard(env, context, run, "Mysterious Shard L", c.left, c.top, 3);
        }else{
            dig_shard(env, context, run, "Mysterious Shard S", c.left, c.top, 2);
        }
    }

    if (!candidates.empty()){
        save_dig_picture(env, context, "shards-dug");
    }

    //  Uncover each find with the pick. An item only comes out when every
    //  one of its cells is cleared. From the find's colour, guess which
    //  items it can be and every place each could sit (the find being one
    //  of its cells). Then pick the cells that every guess still left
    //  shares, or else the cell most guesses share, crossing off guesses
    //  as cells turn out empty, until one item's cells are all open.
    //  Shards were dug above; finds go in the order pink, others,
    //  red/statue boxes. The hammer stays away from finds.
    {
        std::vector<std::pair<int, int>> visited;
        ui_phase("Digging: uncovering finds with the pick");
        //  Items known on this wall: the shards dug above, then each find.
        int items_seen = (int)candidates.size();
        std::vector<std::pair<int, int>> all_finds = run.finds;
        for (int pass = 0; pass < 2 && !run.wall_done; pass++){
        if (pass == 1){
            //  The wall said how many items it holds. If some weren't found
            //  by the pattern, look for them with the pick in the cells
            //  between the pattern's, while there's strength to spare.
            if (g_wall_items <= items_seen || WALL_STRENGTH - g_wall_used < 10){
                break;
            }
            env.log(
                "The wall holds " + std::to_string(g_wall_items) + " item(s); found " + std::to_string(items_seen) +
                ". Looking between the pattern's cells.", COLOR_BLUE
            );
            ui_phase("Digging: looking for the rest");
            std::vector<std::pair<int, int>> fresh;
            const int MORE_COLS[] = {2, 5, 8, 11, 0, 3, 6, 9, 12};
            const int MORE_ROWS[] = {2, 5, 8, 0, 3, 6, 9};
            for (int r : MORE_ROWS){
                for (int c : MORE_COLS){
                    if (run.wall_done || WALL_STRENGTH - g_wall_used < 6 ||
                        items_seen + (int)fresh.size() >= g_wall_items
                    ){
                        break;
                    }
                    bool known = false;
                    for (const auto& v : visited){
                        known |= std::abs(v.first - c) <= 1 && std::abs(v.second - r) <= 1;
                    }
                    for (const auto& f : all_finds){
                        known |= std::abs(f.first - c) <= 1 && std::abs(f.second - r) <= 1;
                    }
                    for (const Candidate& cand : candidates){
                        int size = cand.kind == DigCellKind::SHARD_L ? 3 : 2;
                        known |= c >= cand.left - 1 && c <= cand.left + size && r >= cand.top - 1 && r <= cand.top + size;
                    }
                    for (const auto& f : fresh){
                        known |= std::abs(f.first - c) <= 2 && std::abs(f.second - r) <= 2;
                    }
                    if (known){
                        continue;
                    }
                    move_to(context, run, c, r);
                    DigCellReading reading = dig_cell(env, context, run);
                    if (run.wall_done){
                        break;
                    }
                    //  A shard piece: dig the shard out now, it's the priority.
                    if ((reading.kind == DigCellKind::SHARD_S || reading.kind == DigCellKind::SHARD_L) && DIG_PINK){
                        int size = reading.kind == DigCellKind::SHARD_L ? 3 : 2;
                        Candidate cand{reading.kind, c - (reading.part - 1) % size, r - (reading.part - 1) / size};
                        env.log("Shard piece at cell (" + std::to_string(c + 1) + ", " + std::to_string(r + 1) + "). Digging it out now.", COLOR_BLUE);
                        dig_shard(env, context, run, size == 3 ? "Mysterious Shard L" : "Mysterious Shard S", cand.left, cand.top, size);
                        candidates.push_back(cand);
                        items_seen++;
                        continue;
                    }
                    //  A pink tip: probably a shard next to this cell.
                    if (reading.kind == DigCellKind::UNKNOWN && DIG_PINK &&
                        (reading.best_name.find("magenta tip") != std::string::npos ||
                         reading.best_name.find("shard pink") != std::string::npos)
                    ){
                        env.log("Pink tip at cell (" + std::to_string(c + 1) + ", " + std::to_string(r + 1) + "). Will dig around it.", COLOR_BLUE);
                        pink_cells.emplace_back(c, r);
                        fresh.emplace_back(c, r);
                        continue;
                    }
                    if (reading.kind == DigCellKind::SHARD_S || reading.kind == DigCellKind::SHARD_L ||
                        (reading.kind == DigCellKind::UNKNOWN && !still_covered(reading))
                    ){
                        context.wait_for_all_requests();
                        VideoSnapshot look = env.console.video().snapshot();
                        CellEdges edges;
                        if (look){
                            edges = cell_edges(*look.frame, c, r);
                        }
                        if (edges.centre >= ITEM_CENTRE_MIN || edges.white >= ITEM_WHITE_MIN ||
                            reading.kind != DigCellKind::UNKNOWN
                        ){
                            env.log("Found another item at cell (" + std::to_string(c + 1) + ", " + std::to_string(r + 1) + ").", COLOR_BLUE);
                            fresh.emplace_back(c, r);
                        }
                    }
                }
            }
            if (fresh.empty()){
                break;
            }
            run.finds = fresh;
            all_finds.insert(all_finds.end(), fresh.begin(), fresh.end());
            ui_phase("Digging: uncovering finds with the pick");
        }
        for (const std::pair<int, int>& find : run.finds){
            if (run.wall_done){
                break;
            }
            bool done_before = false;
            for (const auto& v : visited){
                done_before |= v == find;
            }
            if (done_before){
                continue;   //  Part of an item already uncovered.
            }
            //  A find on or right next to a shard dug out above was that
            //  shard (its pink tip or corner): nothing more to dig there.
            bool shard_done = false;
            for (const Candidate& c : candidates){
                int size = c.kind == DigCellKind::SHARD_L ? 3 : 2;
                shard_done |= find.first >= c.left - 1 && find.first <= c.left + size &&
                    find.second >= c.top - 1 && find.second <= c.top + size;
            }
            if (shard_done){
                env.log(
                    "Find at cell (" + std::to_string(find.first + 1) + ", " + std::to_string(find.second + 1) +
                    ") is the shard already dug out. Skipping it."
                );
                continue;
            }
            items_seen++;
            //  The find itself: open it fully and read its colour.
            move_to(context, run, find.first, find.second);
            DigCellReading find_reading = dig_cell(env, context, run);
            if (run.wall_done){
                break;
            }
            context.wait_for_all_requests();
            VideoSnapshot frame = env.console.video().snapshot();
            if (!frame){
                continue;
            }
            ItemGuess guess = guess_item(*frame.frame, find.first, find.second);
            //  Pink tips are probably Mysterious Shards: always dug.
            bool pink = false;
            for (const auto& p : pink_cells){
                pink |= p == find;
            }
            pink &= (bool)DIG_PINK;
            if (!pink && !wanted(guess.colour)){
                env.log(
                    "Find at cell (" + std::to_string(find.first + 1) + ", " + std::to_string(find.second + 1) +
                    ") looks " + guess.colour + ", which isn't ticked. Leaving it."
                );
                visited.push_back(find);
                continue;
            }
            //  An item that has been fully uncovered is collected and leaves
            //  an empty hole. Nothing left to dig for this find.
            if (find_reading.kind == DigCellKind::HOLE && guess.colour == "unclear"){
                env.log(
                    "Find at cell (" + std::to_string(find.first + 1) + ", " + std::to_string(find.second + 1) +
                    ") is an empty hole now: already dug out. Skipping it."
                );
                visited.push_back(find);
                continue;
            }
            env.log(
                "Find at cell (" + std::to_string(find.first + 1) + ", " + std::to_string(find.second + 1) +
                ") looks " + guess.colour + ": " + guess.names() + "."
            );
            std::vector<std::pair<int, int>> item{find};
            std::vector<std::pair<int, int>> empty;
            //  Which sides of each open item cell the item shows along.
            std::vector<std::pair<std::pair<int, int>, CellEdges>> item_edges{
                {find, cell_edges(*frame.frame, find.first, find.second)}
            };
            visited.push_back(find);
            bool finished = false;
            //  Items not in the shape list (other stones, plates, fossils,
            //  up to 4x5): follow the item cell by cell instead, opening
            //  every neighbour of an item cell until it's ringed by empties.
            bool follow = false;
            for (size_t step = 0; step < 30 && !run.wall_done; step++){
                std::vector<Placement> places;
                if (!follow){
                    places = placements(guess, find, item, empty);
                    if (places.empty()){
                        env.log("No listed item shape fits what's open round this find. Following it cell by cell.", COLOR_ORANGE);
                        follow = true;
                    }
                }
                if (follow){
                    //  Every unopened neighbour of an item cell, as a guess.
                    const int DIR4[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                    for (const auto& cell : item){
                        Placement p;
                        for (const auto& d : DIR4){
                            int col = cell.first + d[0];
                            int row = cell.second + d[1];
                            if (col < 0 || row < 0 || col >= DIG_COLUMNS || row >= DIG_ROWS ||
                                std::abs(col - find.first) > 4 || std::abs(row - find.second) > 4
                            ){
                                continue;
                            }
                            p.cells.emplace_back(col, row);
                        }
                        places.push_back(std::move(p));
                    }
                }
                //  How many guesses each unopened cell is in.
                std::vector<std::pair<std::pair<int, int>, size_t>> counts;
                for (const Placement& p : places){
                    for (const auto& cell : p.cells){
                        bool open = false;
                        for (const auto& c : item){
                            open |= c == cell;
                        }
                        for (const auto& c : empty){
                            open |= c == cell;
                        }
                        if (open){
                            continue;
                        }
                        bool counted = false;
                        for (auto& entry : counts){
                            if (entry.first == cell){
                                entry.second++;
                                counted = true;
                            }
                        }
                        if (!counted){
                            counts.emplace_back(cell, 1);
                        }
                    }
                }
                if (counts.empty()){
                    finished = true;    //  Every cell of every guess left is open.
                    break;
                }
                //  Shared by most guesses first; ties go to the cell the
                //  item shows along (edge colour), then nearest the find.
                std::pair<int, int> next = counts[0].first;
                double best = -1;
                for (const auto& entry : counts){
                    int dc = entry.first.first - find.first;
                    int dr = entry.first.second - find.second;
                    double score = (double)entry.second * 10 - std::abs(dc) - std::abs(dr);
                    const int DIR[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                    for (const auto& known : item_edges){
                        for (int k = 0; k < 4; k++){
                            if (known.first.first + DIR[k][0] == entry.first.first &&
                                known.first.second + DIR[k][1] == entry.first.second &&
                                known.second.side[k] >= ITEM_EDGE_MIN
                            ){
                                score += 5;
                            }
                        }
                    }
                    if (score > best){
                        best = score;
                        next = entry.first;
                    }
                }
                move_to(context, run, next.first, next.second);
                DigCellReading reading = dig_cell(env, context, run);
                visited.push_back(next);
                if (run.wall_done){
                    break;
                }
                context.wait_for_all_requests();
                frame = env.console.video().snapshot();
                if (!frame){
                    break;
                }
                CellEdges edges = cell_edges(*frame.frame, next.first, next.second);
                bool is_item = reading.kind == DigCellKind::SHARD_S || reading.kind == DigCellKind::SHARD_L ||
                    (reading.kind == DigCellKind::UNKNOWN && !still_covered(reading) &&
                        (edges.centre >= ITEM_CENTRE_MIN || edges.white >= ITEM_WHITE_MIN));
                (is_item ? item : empty).push_back(next);
                if (is_item){
                    item_edges.emplace_back(next, edges);
                }
            }
            env.log(
                "Picked round the find at cell (" + std::to_string(find.first + 1) + ", " + std::to_string(find.second + 1) +
                "): " + std::to_string(item.size()) + " item cell(s), " + std::to_string(empty.size()) +
                " empty" + (finished ? ", all its cells open" : ", not finished") + ". Strikes used " +
                std::to_string(g_wall_used) + " of " + std::to_string(WALL_STRENGTH) + ".", COLOR_BLUE
            );
        }
        }   //  pass
        //  The hammer only sweeps away from the finds now.
        g_find_cells = visited;
        for (const auto& find : all_finds){
            g_find_cells.push_back(find);
        }
        run.finds.clear();
        if (!run.wall_done){
            save_dig_picture(env, context, "picked");
        }
    }

    hammer_until_done(env, context, run);

    //  The result text boxes ("The wall collapsed!", "You got ...!") are all
    //  read and dismissed one by one in read_results. No blind A here: it
    //  could skip a find.
    read_results(env, context);
}



void MysteriousShardFarmer::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    MysteriousShardFarmer_Descriptor::Stats& stats = env.current_stats<MysteriousShardFarmer_Descriptor::Stats>();

    //  Load every template up front so a missing file fails before any input.
    UndergroundTemplates::instance();

    m_shards_s = 0;
    m_shards_l = 0;
    g_items.clear();
    FarmerOverlay ui(env.console.overlay());
    g_ui = &ui;
    struct ClearUi{ ~ClearUi(){ g_ui = nullptr; } } clear_ui;

    //  Wake the controller up.
    pbf_press_button(context, BUTTON_B, 100ms, 300ms);
    pbf_press_button(context, BUTTON_B, 100ms, 300ms);
    pbf_press_button(context, BUTTON_B, 100ms, 300ms);

    uint64_t trips = 0;
    size_t empty_trips = 0;
    g_failed_arrivals = 0;
    g_surface_pictured = false;
    while (points() < TARGET_POINTS){
        if (MAX_TRIPS != 0 && trips >= MAX_TRIPS){
            env.log("Reached the trip limit.", COLOR_ORANGE);
            break;
        }
        trips++;
        stats.m_trips++;
        env.update_stats();
        update_overlay(env, m_shards_s, m_shards_l, points(), TARGET_POINTS);
        env.log(
            "Trip " + std::to_string(trips) + ": Shard S " + std::to_string(m_shards_s) +
            ", Shard L " + std::to_string(m_shards_l) +
            ", slates " + std::to_string(points()) + " / " + std::to_string(TARGET_POINTS),
            COLOR_PURPLE
        );
        send_program_status_notification(env, NOTIFICATION_STATUS_UPDATE);

        uint64_t digs_before = stats.m_digs.load();
        go_underground(env, context);
        if (g_failed_arrivals >= 6){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "Couldn't get underground six trips in a row. Check that the Explorer Kit is the "
                "only registered item and that the player is standing outdoors.",
                env.console
            );
        }
        if (!navigate(env, context)){
            env.log("Couldn't read the minimap. Falling back to walking up-left.", COLOR_ORANGE);
            search(env, context);
        }
        return_to_surface(env, context);

        //  Something is wrong if trip after trip finds nothing to dig.
        //  Stop rather than press buttons all night.
        if (stats.m_digs.load() == digs_before){
            empty_trips++;
        }else{
            empty_trips = 0;
        }
        if (empty_trips >= 20){
            OperationFailedExceptionWithScreenshot::fire(
                ErrorReportMode::NO_ERROR_REPORT,
                "No dig in the last 20 trips. Stopping so nothing goes wrong while unattended.",
                env.console
            );
        }
    }

    env.update_stats();
    send_program_finished_notification(env, NOTIFICATION_PROGRAM_FINISH);
}



}
}
}
