/*  BDSP Blink Seed Finder
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <stdint.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <memory>
#include <string>
#include <vector>
#include <opencv2/imgproc.hpp>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Concurrency/Mutex.h"
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/GlobalAutoPaths.h"
#include "CommonFramework/ImageTypes/ImageRGB32.h"
#include "CommonFramework/ImageTypes/ImageRGB32_OpenCV.h"
#include "CommonFramework/VideoPipeline/VideoFeed.h"
#include "CommonFramework/VideoPipeline/VideoOverlayScopes.h"
#include "GameConsole/Framework/ConsoleSystemSession.h"
#include "Pokemon/Pokemon_Strings.h"
#include "Pokemon/Pokemon_Xorshift128.h"
#include "NintendoSwitch/Commands/NintendoSwitch_Commands_PushButtons.h"
#include "PokemonBDSP/Inference/PokemonBDSP_DialogDetector.h"
#include "PokemonBDSP/Inference/PokemonBDSP_MapDetector.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_BlinkScenes.h"
#include "PokemonBDSP/Inference/Rng/PokemonBDSP_EyeBlinkDetector.h"
#include "PokemonBDSP_RngScripts.h"
#include "PokemonBDSP_BlinkSeedFinder.h"

namespace PokemonAutomation{
namespace NintendoSwitch{
namespace PokemonBDSP{

using namespace Pokemon;
using namespace std::chrono_literals;


//
//  The strip across the top of the video, like the Static Encounter RNG's:
//  what the program is doing on the left, the blinks in the middle and the
//  seed on the right, each with a smaller grey line under it.
//
class SeedFinderText{
public:
    void set_text(std::string text, Color color = COLOR_WHITE){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::TEXT;
        m_text = std::move(text);
        m_color = color;
    }
    //  "Watching for m:ss" from "start", counting up.
    void set_elapsed(std::string prefix, WallClock start){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::ELAPSED;
        m_text = std::move(prefix);
        m_start = start;
    }
    //  Mirrors a display option's text, such as the blink progress.
    void set_mirror(StringOption* source){
        LockGuard<Mutex> lg(m_lock);
        m_mode = Mode::MIRROR;
        m_source = source;
    }

    std::string current(Color& color){
        LockGuard<Mutex> lg(m_lock);
        switch (m_mode){
        case Mode::TEXT:
            color = m_color;
            return m_text;
        case Mode::ELAPSED:{
            uint64_t seconds = (uint64_t)std::chrono::duration_cast<std::chrono::seconds>(
                current_time() - m_start
            ).count();
            color = COLOR_WHITE;
            return m_text + std::to_string(seconds / 60) + ":"
                + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
        }
        case Mode::MIRROR:{
            color = COLOR_CYAN;
            std::string text = m_source == nullptr ? std::string() : (std::string)*m_source;
            if (text.empty() || text == "-"){
                return "Blinks: none yet";
            }
            if (text.find(" / ") != std::string::npos){
                return "Blinks " + text;
            }
            return text;
        }
        }
        color = COLOR_WHITE;
        return "";
    }

private:
    enum class Mode{
        TEXT,
        ELAPSED,
        MIRROR,
    };
    Mutex m_lock;
    Mode m_mode = Mode::TEXT;
    std::string m_text;
    Color m_color = COLOR_WHITE;
    WallClock m_start;
    StringOption* m_source = nullptr;
};

//  Registers itself as an overlay stat that shows nothing, so the overlay's
//  stats thread calls get_current() about every 100 ms to refresh the texts.
//  A text already on the overlay is never written to: the new message goes
//  into the other of two buffers, added before the old one is removed.
class SeedFinderOverlay : public OverlayStat{
public:
    static constexpr double STRIP_WIDTH = 0.77;
    static constexpr double STRIP_HEIGHT = 0.075;
    static constexpr double STRIP_TOP = 0.0;

    SeedFinderOverlay(VideoOverlay& overlay)
        : m_overlay(overlay)
        , m_slots{
            Slot(0.010, STRIP_TOP + 0.032, 2.0), Slot(0.010, STRIP_TOP + 0.062, 1.6),
            Slot(0.300, STRIP_TOP + 0.032, 2.0), Slot(0.300, STRIP_TOP + 0.062, 1.6),
            Slot(0.540, STRIP_TOP + 0.032, 2.0), Slot(0.540, STRIP_TOP + 0.062, 1.6),
        }
    {
        ImageRGB32 shade(4, 4);
        shade.fill(0xb4000000);     //  black, about 70% opaque
        m_background = std::make_unique<OverlayImageScope>(
            overlay, std::move(shade), ImageFloatBox(0, STRIP_TOP, STRIP_WIDTH, STRIP_HEIGHT)
        );
        phase.set_text("Starting");
        blinks.set_text("Blinks: not watching yet", COLOR_CYAN);
        seed.set_text("Seed: not found yet");
        overlay.add_stat(*this);
    }
    ~SeedFinderOverlay(){
        m_overlay.remove_stat(*this);
        for (Slot& slot : m_slots){
            if (slot.shown >= 0){
                remove_buffer(slot, slot.shown);
            }
        }
    }

    SeedFinderText phase;       //  top left
    SeedFinderText detail;      //  under it
    SeedFinderText blinks;      //  top middle
    SeedFinderText elapsed;     //  under it
    SeedFinderText seed;        //  top right
    SeedFinderText seed_more;   //  under it

    virtual OverlayStatSnapshot get_current() override{
        SeedFinderText* sources[] = {&phase, &detail, &blinks, &elapsed, &seed, &seed_more};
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


//  Template = the box minus this much on each side.
const double SEED_CAPTURE_INSET = 0.18;
const size_t SEED_CAPTURE_ATTEMPTS = 5;
const size_t SEED_CAPTURE_CHECKS = 12;
const size_t SEED_CAPTURE_CHECKS_NEEDED = 10;
const double SEED_CAPTURE_MIN_MATCH = 0.85;


ImageRGB32 capture_open_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& box
){
    ImageFloatBox inner(
        box.x + box.width * SEED_CAPTURE_INSET,
        box.y + box.height * SEED_CAPTURE_INSET,
        box.width * (1 - 2 * SEED_CAPTURE_INSET),
        box.height * (1 - 2 * SEED_CAPTURE_INSET)
    );
    for (size_t attempt = 0; attempt < SEED_CAPTURE_ATTEMPTS; attempt++){
        context.wait_until(current_time() + 400ms);
        VideoSnapshot frame = env.console.video().snapshot();
        if (!frame){
            env.log("No video frame to capture the eye from yet.", COLOR_ORANGE);
            continue;
        }
        ImageViewRGB32 crop = extract_box_reference(*frame.frame, inner);
        if (!crop){
            continue;
        }
        //  The detector compares at 1080p scale.
        ImageRGB32 eye;
        size_t height = frame->height();
        if (height == BDSP_TEMPLATE_REFERENCE_HEIGHT){
            eye = crop.copy();
        }else{
            double scale = (double)BDSP_TEMPLATE_REFERENCE_HEIGHT / (double)height;
            size_t w = (size_t)std::llround((double)crop.width() * scale);
            size_t h = (size_t)std::llround((double)crop.height() * scale);
            if (w == 0 || h == 0){
                continue;
            }
            eye = crop.scale_to(w, h);
        }

        //  A capture taken mid-blink matches the open eye badly afterwards.
        size_t good = 0;
        try{
            EyeBlinkDetector detector(eye, box);
            for (size_t c = 0; c < SEED_CAPTURE_CHECKS; c++){
                context.wait_until(current_time() + 200ms);
                VideoSnapshot next = env.console.video().snapshot();
                if (next && detector.match(*next.frame) >= SEED_CAPTURE_MIN_MATCH){
                    good++;
                }
            }
        }catch (InternalProgramError&){
            env.log("The captured eye area is a flat colour. Is the box on the eye?", COLOR_ORANGE);
            continue;
        }
        if (good >= SEED_CAPTURE_CHECKS_NEEDED){
            env.log("Captured the eye from the screen (" + std::to_string(eye.width()) + "x"
                + std::to_string(eye.height()) + "); it matched " + std::to_string(good) + " of "
                + std::to_string(SEED_CAPTURE_CHECKS) + " following frames.", COLOR_BLUE);
            return eye;
        }
        env.log("Eye capture " + std::to_string(attempt + 1) + " held up in only "
            + std::to_string(good) + " of " + std::to_string(SEED_CAPTURE_CHECKS)
            + " frames (probably caught a blink). Trying again.", COLOR_ORANGE);
    }
    throw UserSetupError(env.logger(),
        "Could not capture a steady image of the eye. Put the Eye Box snugly around the "
        "eye (the overlay shows it), keep the player still, and make sure nothing moves "
        "inside the box."
    );
}


BlinkRecovery find_seed_from_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const ImageFloatBox& box, uint8_t player_model, bool capture,
    const BlinkRecoveryConfig& config, BlinkCollectionDisplay& display,
    const SeedFinderStep& on_step
){
    std::vector<BdspEyeTemplate> setups = bedroom_eye_templates(player_model);
    setups[0].box = box;
    std::vector<ImageRGB32> eyes;
    if (capture){
        if (on_step){
            on_step("Capturing the eye");
        }
        env.log("Capturing the eye from the screen. Keep still.");
        eyes.emplace_back(capture_open_eye(env, context, box));
    }else{
        eyes = load_eye_templates(setups);
    }
    std::vector<std::unique_ptr<EyeBlinkWatcher>> watchers;
    std::vector<PeriodicInferenceCallback> callbacks;
    make_blink_watchers(setups, eyes, watchers, callbacks);

    BlinkRecoveryConfig one = config;
    one.npcs = 1;
    if (on_step){
        on_step("Watching the blinks");
    }
    env.log("Finding the seed from the blinks. Keep still. For the first 3 minutes the "
        "program learns what a blink looks like, then logs every blink seen so far at once.");
    BlinkRecovery recovery = recover_state_from_blinks(env, context, watchers, callbacks, display, one);
    if (recovery.success){
        uint64_t seed0 = 0;
        uint64_t seed1 = 0;
        xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
        env.log("State confirmed over " + std::to_string(recovery.events) + " rolls.", COLOR_BLUE);
        env.log("PokeFinder seeds: " + tostr_hex_padded(16, seed0)
            + " " + tostr_hex_padded(16, seed1), COLOR_BLUE);
    }
    return recovery;
}



static const EnumDropdownDatabase<BlinkSeedFinder::EyeSource>& seed_finder_eye_source_database(){
    static const EnumDropdownDatabase<BlinkSeedFinder::EyeSource> database({
        {BlinkSeedFinder::EyeSource::CAPTURE, "capture",
            "Capture it from the screen (works anywhere)"},
        {BlinkSeedFinder::EyeSource::BEDROOM, "bedroom",
            "Stock bedroom image for the Player Model above"},
    });
    return database;
}


static const EnumDropdownDatabase<BlinkSeedFinder::RouteChoice>& seed_finder_route_database(){
    static const EnumDropdownDatabase<BlinkSeedFinder::RouteChoice> database({
        {BlinkSeedFinder::RouteChoice::RAMANAS_CAVE, "ramanas-cave", "Ramanas Park cave (built in)"},
        {BlinkSeedFinder::RouteChoice::NONE, "none", "Nothing (watch where I stand)"},
        {BlinkSeedFinder::RouteChoice::CUSTOM, "custom", "Custom route below"},
    });
    return database;
}


//  X opens the menu, which wraps, so + (Check Map) is used to open the map.
//  The map cursor stops at the edges: Down held 6 s and Right held 6 s pin it to the
//  bottom right corner, and 23 Left taps from there is Route 221, which flies
//  to Ramanas Park (from the author's tests, 400 ms between presses). A picks it, A answers Yes to flying. Then the walk into the
//  cave, and Down turns the player to face the camera. Measured with 400 ms
//  between presses.
static const char* RAMANAS_FLY_ROUTE =
    "X WAIT:1500 PLUS WAIT:2500 "
    "DOWN:6000 RIGHT:6000 "
    "LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT LEFT "
    "A WAIT:1000 A";
static const char* RAMANAS_WALK_ROUTE =
    "WAIT:4500 WALK_UP:8000 LEFT:300 WALK_UP:3000 WAIT:3000 DOWN WAIT:1000";
const Milliseconds RAMANAS_GAP = 400ms;

//  After the second A the flight has taken the map away. If the map is still
//  up, the game said "You can't use that here." (the player is already in
//  Ramanas Park) and the second A only cleared that message.
const size_t RAMANAS_MAP_CHECKS = 5;
const size_t RAMANAS_MAP_CHECKS_NEEDED = 4;

static void use_explorer_kit(SingleSwitchProgramEnvironment& env, ProControllerContext& context);

void go_to_ramanas_cave(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    const SeedFinderStep& on_step
){
    auto step = [&](const char* text){
        if (on_step){
            on_step(text);
        }
    };
    step("Flying to Ramanas Park");
    Script fly = parse_script(env.logger(), "Ramanas Park flight", RAMANAS_FLY_ROUTE, RAMANAS_GAP);
    run_script(env, context, "Fly to Ramanas Park", fly);
    context.wait_for(std::chrono::milliseconds(2500));

    step("Checking the flight worked");
    MapDetector map;
    VideoOverlaySet overlays(env.console.overlay());
    map.make_overlays(overlays);
    size_t seen = 0;
    for (size_t c = 0; c < RAMANAS_MAP_CHECKS; c++){
        VideoSnapshot frame = env.console.video().snapshot();
        if (frame && map.detect(*frame.frame)){
            seen++;
        }
        context.wait_for(std::chrono::milliseconds(200));
    }
    env.log("Map still showing in " + std::to_string(seen) + " of "
        + std::to_string(RAMANAS_MAP_CHECKS) + " frames after choosing Ramanas Park.");
    if (seen >= RAMANAS_MAP_CHECKS_NEEDED){
        step("Could not fly: closing the map");
        //  Close the map and the menu again before stopping.
        pbf_press_button(context, BUTTON_B, 80ms, 1000ms);
        pbf_press_button(context, BUTTON_B, 80ms, 1500ms);
        context.wait_for_all_requests();
        throw UserSetupError(env.logger(),
            "Please move to a spot where you can fly from. The game would not fly to Ramanas "
            "Park (\"You can't use that here.\"), probably because you are already in it."
        );
    }

    step("Walking into the cave");
    Script walk = parse_script(env.logger(), "Ramanas Park cave walk", RAMANAS_WALK_ROUTE, RAMANAS_GAP);
    run_script(env, context, "Walk into the Ramanas Park cave", walk);

    step("Stopping the fidget and zooming in");
    //  + and the Explorer Kit, wherever it is on the wheel, so the player stops
    //  fidgeting, then a quick double Home for the Switch zoom on the eye.
    use_explorer_kit(env, context);
    pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
    pbf_press_button(context, BUTTON_HOME, 50ms, 2000ms);
    context.wait_for_all_requests();
    env.log("Stopped the fidgeting (Explorer Kit) and zoomed in (Home twice).");
}

//  ---------------------------------------------------------------------------
//  Automatic Eye Box, from the Static Encounter RNG's (tested live there):
//  match the stock eye template for the player model, pairs of eyes only, then
//  confirm with a blink. Kept in its own namespace so these names never clash
//  with the Static Encounter RNG's file-local copies.
//  ---------------------------------------------------------------------------
namespace EyeLocator{
namespace{

double seconds_from(WallClock start){
    return std::chrono::duration<double>(current_time() - start).count();
}

//  Spots an eye from its blinks: a small patch that changes for about 0.1 s
//  and goes back, while everything around it stays still.
class EyeBlinkSpotter{
public:
    EyeBlinkSpotter(size_t width, size_t height, size_t cell)
        : m_width(width), m_height(height), m_cell(cell)
        , m_cols(width / cell), m_rows(height / cell)
    {}

    //  luma: width * height bytes, row by row. t in seconds, increasing.
    void add_frame(double t, const std::vector<uint8_t>& luma){
        Frame frame;
        frame.t = t;
        frame.cells.assign(m_cols * m_rows, 0.f);
        const float area = (float)(m_cell * m_cell);
        for (size_t r = 0; r < m_rows; r++){
            for (size_t y = r * m_cell; y < (r + 1) * m_cell; y++){
                const uint8_t* row = luma.data() + y * m_width;
                for (size_t c = 0; c < m_cols; c++){
                    uint32_t sum = 0;
                    const uint8_t* ptr = row + c * m_cell;
                    for (size_t x = 0; x < m_cell; x++){
                        sum += ptr[x];
                    }
                    frame.cells[r * m_cols + c] += (float)sum;
                }
            }
        }
        for (float& value : frame.cells){
            value /= area;
        }
        m_frames.push_back(std::move(frame));
        evaluate();
    }

    //  Blinks seen within radius (region pixels) of (x, y).
    size_t blinks_near(double x, double y, double radius) const{
        size_t count = 0;
        for (const Blink& blink : m_blinks){
            double dx = blink.x - x;
            double dy = blink.y - y;
            if (std::sqrt(dx * dx + dy * dy) <= radius){
                count++;
            }
        }
        return count;
    }

private:
    static constexpr double BASELINE_GAP_SECONDS = 0.25;
    static constexpr double BASELINE_SECONDS = 0.35;
    static constexpr float MIN_CHANGE = 8.f;
    static constexpr float NOISE_FACTOR = 4.f;
    static constexpr size_t MAX_CELLS = 60;
    static constexpr size_t MAX_SPAN_CELLS = 18;
    static constexpr size_t LINK_CELLS = 4;
    static constexpr size_t MAX_CHANGED_SHARE = 5;
    static constexpr double SAME_BLINK_SECONDS = 0.5;
    static constexpr double GROUP_RADIUS_CELLS = 7;

    struct Frame{
        double t = 0;
        std::vector<float> cells;
    };
    struct Blink{
        double t = 0;
        double x = 0;
        double y = 0;
        double strength = 0;
    };

    void evaluate(){
        while (m_next < m_frames.size()){
            double tm = m_frames[m_next].t;
            if (m_frames.back().t < tm + BASELINE_GAP_SECONDS + BASELINE_SECONDS){
                break;
            }
            evaluate_frame(m_next);
            m_next++;
        }
        while (m_next > 0 && m_frames.size() > 1
            && m_frames.front().t < m_frames[m_next].t - BASELINE_GAP_SECONDS - BASELINE_SECONDS - 0.05
        ){
            m_frames.pop_front();
            m_next--;
        }
    }

    void evaluate_frame(size_t index){
        const Frame& frame = m_frames[index];
        const double tm = frame.t;
        std::vector<const Frame*> before;
        std::vector<const Frame*> after;
        for (const Frame& other : m_frames){
            double dt = other.t - tm;
            if (dt <= -BASELINE_GAP_SECONDS && dt >= -BASELINE_GAP_SECONDS - BASELINE_SECONDS){
                before.push_back(&other);
            }else if (dt >= BASELINE_GAP_SECONDS && dt <= BASELINE_GAP_SECONDS + BASELINE_SECONDS){
                after.push_back(&other);
            }
        }
        if (before.size() < 2 || after.size() < 2){
            return;
        }
        const size_t count = m_cols * m_rows;
        std::vector<float> scores(count, 0.f);
        size_t changed = 0;
        for (size_t i = 0; i < count; i++){
            float pre = 0;
            float post = 0;
            for (const Frame* f : before){
                pre += f->cells[i];
            }
            for (const Frame* f : after){
                post += f->cells[i];
            }
            pre /= (float)before.size();
            post /= (float)after.size();
            float noise = 0;
            for (const Frame* f : before){
                noise += std::abs(f->cells[i] - pre);
            }
            for (const Frame* f : after){
                noise += std::abs(f->cells[i] - post);
            }
            noise /= (float)(before.size() + after.size());
            float value = frame.cells[i];
            float score = std::min(std::abs(value - pre), std::abs(value - post)) - std::abs(pre - post);
            float threshold = std::max(MIN_CHANGE, NOISE_FACTOR * noise + 2.f);
            if (score <= threshold){
                continue;
            }
            scores[i] = score;
            changed++;
        }
        if (changed == 0 || changed * MAX_CHANGED_SHARE > count){
            return;
        }
        std::vector<uint8_t> seen(count, 0);
        std::vector<size_t> stack;
        const long cols = (long)m_cols;
        const long rows = (long)m_rows;
        const long link = (long)LINK_CELLS;
        for (size_t start = 0; start < count; start++){
            if (scores[start] <= 0 || seen[start]){
                continue;
            }
            seen[start] = 1;
            stack.assign(1, start);
            size_t cells = 0;
            size_t c0 = m_cols, r0 = m_rows, c1 = 0, r1 = 0;
            double sx = 0, sy = 0, sw = 0;
            while (!stack.empty()){
                size_t i = stack.back();
                stack.pop_back();
                cells++;
                long r = (long)(i / m_cols);
                long c = (long)(i % m_cols);
                c0 = std::min(c0, (size_t)c);
                r0 = std::min(r0, (size_t)r);
                c1 = std::max(c1, (size_t)c);
                r1 = std::max(r1, (size_t)r);
                double w = (double)scores[i];
                sx += ((double)c + 0.5) * (double)m_cell * w;
                sy += ((double)r + 0.5) * (double)m_cell * w;
                sw += w;
                for (long nr = std::max(0L, r - link); nr <= std::min(rows - 1, r + link); nr++){
                    for (long nc = std::max(0L, c - link); nc <= std::min(cols - 1, c + link); nc++){
                        size_t n = (size_t)(nr * cols + nc);
                        if (scores[n] > 0 && !seen[n]){
                            seen[n] = 1;
                            stack.push_back(n);
                        }
                    }
                }
            }
            if (cells > MAX_CELLS || c1 - c0 + 1 > MAX_SPAN_CELLS || r1 - r0 + 1 > MAX_SPAN_CELLS){
                continue;
            }
            Blink blink;
            blink.t = tm;
            blink.x = sx / sw;
            blink.y = sy / sw;
            blink.strength = sw;
            add_blink(blink);
        }
    }

    void add_blink(Blink blink){
        for (size_t c = m_blinks.size(); c > 0; c--){
            Blink& earlier = m_blinks[c - 1];
            if (blink.t - earlier.t > SAME_BLINK_SECONDS){
                break;
            }
            double dx = blink.x - earlier.x;
            double dy = blink.y - earlier.y;
            if (std::sqrt(dx * dx + dy * dy) <= GROUP_RADIUS_CELLS * (double)m_cell){
                if (blink.strength > earlier.strength){
                    blink.t = earlier.t;
                    earlier = blink;
                }
                return;
            }
        }
        m_blinks.push_back(blink);
    }

    const size_t m_width;
    const size_t m_height;
    const size_t m_cell;
    const size_t m_cols;
    const size_t m_rows;
    std::deque<Frame> m_frames;
    size_t m_next = 0;
    std::vector<Blink> m_blinks;
};


//  A place where the player's two eyes match the template side by side.
struct EyeMatch{
    ImageFloatBox box;      //  Eye Box for the stronger eye, 0-1 of the frame
    double score = 0;       //  the weaker eye's match, -1 to 1
    double scale = 0;       //  template scale, 1 = unzoomed at 1080p
    double left_x = 0;      //  eye centres, 0-1 of the frame
    double right_x = 0;
    double y = 0;
};
struct EyeScales{
    double min;
    double max;
    double step;
};
const EyeScales EYE_SCALES_UNZOOMED{0.80, 1.30, 0.05};
const EyeScales EYE_SCALES_ZOOMED{1.50, 3.20, 0.10};

struct EyePeak{
    double value;
    int x;
    int y;
};
void eye_match_peaks(const cv::Mat& result, int tw, int th, std::vector<EyePeak>& out){
    cv::Mat r = result.clone();
    for (int k = 0; k < 12; k++){
        double max_value = 0;
        cv::Point location;
        cv::minMaxLoc(r, nullptr, &max_value, nullptr, &location);
        if (max_value < 0.4){
            break;
        }
        out.push_back(EyePeak{max_value, location.x, location.y});
        cv::Rect clear(location.x - tw, location.y - th / 2, 2 * tw + 1, th + 1);
        clear &= cv::Rect(0, 0, r.cols, r.rows);
        r(clear).setTo(-1.0);
    }
}

//  Matches the eye template and its mirror at each scale and pairs up matches
//  at one height about an eye-gap apart. Best first, one per place.
std::vector<EyeMatch> locate_eyes(
    const ImageViewRGB32& frame, const ImageFloatBox& region,
    const ImageViewRGB32& eye_template, const EyeScales& scales
){
    std::vector<EyeMatch> ret;
    const int width = (int)frame.width();
    const int height = (int)frame.height();
    if (width == 0 || height == 0 || eye_template.width() == 0){
        return ret;
    }
    cv::Rect area(
        (int)(region.x * width), (int)(region.y * height),
        (int)(region.width * width), (int)(region.height * height)
    );
    area &= cv::Rect(0, 0, width, height);
    cv::Mat roi;
    cv::cvtColor(to_OpenCV_ref(frame)(area), roi, cv::COLOR_BGRA2BGR);
    cv::Mat base;
    cv::cvtColor(to_OpenCV_ref(eye_template), base, cv::COLOR_BGRA2BGR);
    const double frame_scale = (double)height / 1080.0;

    std::vector<EyeMatch> all;
    for (double s = scales.min; s <= scales.max + 1e-9; s += scales.step){
        double f = s * frame_scale;
        int tw = std::max(3, (int)std::lround(base.cols * f));
        int th = std::max(3, (int)std::lround(base.rows * f));
        if (tw >= roi.cols || th >= roi.rows){
            continue;
        }
        cv::Mat t;
        cv::resize(base, t, cv::Size(tw, th), 0, 0, f < 1 ? cv::INTER_AREA : cv::INTER_LINEAR);
        cv::Mat mirrored;
        cv::flip(t, mirrored, 1);
        std::vector<EyePeak> peaks;
        cv::Mat result;
        cv::matchTemplate(roi, t, result, cv::TM_CCOEFF_NORMED);
        eye_match_peaks(result, tw, th, peaks);
        cv::matchTemplate(roi, mirrored, result, cv::TM_CCOEFF_NORMED);
        eye_match_peaks(result, tw, th, peaks);

        for (size_t i = 0; i < peaks.size(); i++){
            for (size_t j = i + 1; j < peaks.size(); j++){
                const EyePeak& a = peaks[i];
                const EyePeak& b = peaks[j];
                int dx = std::abs(a.x - b.x);
                if (std::abs(a.y - b.y) > 0.25 * th || dx < 1.6 * tw || dx > 3.6 * tw){
                    continue;
                }
                double ax = area.x + a.x + tw / 2.0;
                double bx = area.x + b.x + tw / 2.0;
                double ay = area.y + a.y + th / 2.0;
                double by = area.y + b.y + th / 2.0;
                const bool a_stronger = a.value >= b.value;
                double sx = a_stronger ? ax : bx;
                double sy = a_stronger ? ay : by;
                double box_w = std::max(2.2 * tw, 41 * frame_scale);
                double box_h = std::max(1.0 * th, 53 * frame_scale);
                EyeMatch match;
                match.score = std::min(a.value, b.value);
                match.scale = s;
                match.left_x = std::min(ax, bx) / width;
                match.right_x = std::max(ax, bx) / width;
                match.y = (ay + by) / 2 / height;
                match.box = ImageFloatBox(
                    (sx - box_w / 2) / width, (sy - box_h / 2) / height,
                    box_w / width, box_h / height
                );
                all.push_back(match);
            }
        }
    }
    std::sort(all.begin(), all.end(), [](const EyeMatch& a, const EyeMatch& b){
        return a.score > b.score;
    });
    for (const EyeMatch& match : all){
        double cx = (match.left_x + match.right_x) / 2;
        bool repeat = false;
        for (const EyeMatch& kept : ret){
            double kx = (kept.left_x + kept.right_x) / 2;
            if (std::abs(cx - kx) < 0.03 && std::abs(match.y - kept.y) < 0.04){
                repeat = true;
                break;
            }
        }
        if (!repeat){
            ret.push_back(match);
        }
    }
    return ret;
}


//  The Switch zoom's overlay: a black bar of button hints at the top (Switch 1)
//  or the bottom (Switch 2), and a teal border round the picture.
struct ZoomOverlayCheck{
    bool top_bar = false;
    bool bottom_bar = false;
    bool border = false;
    bool hint = false;
};
bool zoom_dark(uint32_t pixel){
    uint32_t r = (pixel >> 16) & 0xff;
    uint32_t g = (pixel >> 8) & 0xff;
    uint32_t b = pixel & 0xff;
    return r < 55 && g < 55 && b < 55;
}
bool zoom_white(uint32_t pixel){
    uint32_t r = (pixel >> 16) & 0xff;
    uint32_t g = (pixel >> 8) & 0xff;
    uint32_t b = pixel & 0xff;
    return r > 190 && g > 190 && b > 190;
}
bool zoom_teal(uint32_t pixel){
    uint32_t r = (pixel >> 16) & 0xff;
    uint32_t g = (pixel >> 8) & 0xff;
    uint32_t b = pixel & 0xff;
    return r < 90 && g > 170 && b > 170;
}
ZoomOverlayCheck detect_zoom_overlay(const ImageViewRGB32& image){
    const size_t width = image.width();
    const size_t height = image.height();
    auto fraction = [&](double x0, double x1, double y0, double y1, bool (*test)(uint32_t)){
        size_t ys = (size_t)(y0 * (double)height);
        size_t ye = std::max(ys + 1, (size_t)(y1 * (double)height));
        size_t xs = (size_t)(x0 * (double)width);
        size_t xe = std::max(xs + 1, (size_t)(x1 * (double)width));
        size_t total = 0;
        size_t hits = 0;
        for (size_t y = ys; y < ye && y < height; y += 2){
            for (size_t x = xs; x < xe && x < width; x += 2){
                total++;
                hits += test(image.pixel(x, y)) ? 1 : 0;
            }
        }
        return total == 0 ? 0.0 : (double)hits / (double)total;
    };

    ZoomOverlayCheck ret;
    auto check_strip = [&](double y0, double y1, bool& bar){
        double dark = fraction(0.01, 0.99, y0, y1, zoom_dark);
        double white = fraction(0.01, 0.99, y0, y1, zoom_white);
        double end = std::max(
            fraction(0.01, 0.33, y0, y1, zoom_dark),
            fraction(0.67, 0.99, y0, y1, zoom_dark)
        );
        bar = dark >= 0.60 && end >= 0.70 && white >= 0.015 && white <= 0.30;
        ret.hint |= dark >= 0.60 && white >= 0.005;
    };
    check_strip(0.005, 0.055, ret.top_bar);
    check_strip(0.945, 0.995, ret.bottom_bar);

    double row = 0;
    auto scan_rows = [&](double y0, double y1){
        size_t ye = std::min(height, (size_t)(y1 * (double)height));
        for (size_t y = (size_t)(y0 * (double)height); y < ye; y++){
            row = std::max(row, fraction(0.05, 0.95, (double)y / (double)height, (double)(y + 1) / (double)height, zoom_teal));
        }
    };
    scan_rows(0.0, 0.12);
    scan_rows(0.86, 1.0);
    double column = 0;
    auto scan_columns = [&](double x0, double x1){
        size_t xe = std::max((size_t)(x0 * (double)width) + 1, std::min(width, (size_t)(x1 * (double)width)));
        for (size_t x = (size_t)(x0 * (double)width); x < xe; x++){
            column = std::max(column, fraction((double)x / (double)width, (double)(x + 1) / (double)width, 0.15, 0.85, zoom_teal));
        }
    };
    scan_columns(0.0, 0.012);
    scan_columns(0.988, 1.0);
    ret.border = row >= 0.80 && column >= 0.80;
    ret.hint |= row >= 0.50 || column >= 0.50;
    return ret;
}

const ImageFloatBox EYE_SEARCH_REGION(0.25, 0.12, 0.50, 0.68);
constexpr double EYE_MATCH_MIN = 0.62;
constexpr double EYE_MATCH_SURE = 0.70;
constexpr size_t EYE_MATCH_FRAMES = 3;
constexpr size_t EYE_MATCH_CANDIDATES = 4;
constexpr double EYE_CONFIRM_SECONDS = 15;
constexpr size_t ZOOM_CHECK_FRAMES = 5;

}   //  anonymous namespace


ScreenZoom detect_screen_zoom(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    size_t zoomed = 0;
    size_t unzoomed = 0;
    size_t frames = 0;
    WallClock last_frame = WallClock::min();
    const WallClock start = current_time();
    while (frames < ZOOM_CHECK_FRAMES && seconds_from(start) < 5){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (!snapshot || snapshot.timestamp == last_frame){
            context.wait_until(current_time() + 50ms);
            continue;
        }
        last_frame = snapshot.timestamp;
        ZoomOverlayCheck check = detect_zoom_overlay(*snapshot.frame);
        frames++;
        if (check.top_bar || check.bottom_bar || check.border){
            zoomed++;
        }else if (!check.hint){
            unzoomed++;
        }
        context.wait_until(current_time() + 200ms);
    }
    std::string counts = std::to_string(zoomed) + " of " + std::to_string(frames) + " frames zoomed, "
        + std::to_string(unzoomed) + " clearly not";
    if (frames > 0 && zoomed * 2 > frames){
        env.log("Switch zoom is on (" + counts + ").", COLOR_BLUE);
        return ScreenZoom::ZOOMED;
    }
    if (frames > 0 && unzoomed * 2 > frames){
        env.log("Switch zoom is off (" + counts + ").", COLOR_BLUE);
        return ScreenZoom::UNZOOMED;
    }
    env.log("Switch zoom unclear (" + counts + "), trying both sizes.", COLOR_ORANGE);
    return ScreenZoom::UNKNOWN;
}


EyeFound find_player_eye(
    SingleSwitchProgramEnvironment& env, ProControllerContext& context,
    uint8_t player_model, ScreenZoom zoom,
    const std::function<void(const std::string&)>& status
){
    EyeFound ret;
    auto say = [&](const std::string& text){
        if (status){
            status(text);
        }
    };
    say("Looking for the eye");
    OverlayBoxScope search_box(env.console.overlay(), COLOR_YELLOW, EYE_SEARCH_REGION, "Looking for the eye");
    const std::string template_name = "PokemonBDSP/Rng/BedroomTemplates/Model-"
        + std::to_string(player_model) + ".png";
    ImageRGB32 eye_template(RESOURCE_PATH() + template_name);

    //  1. Template match, best of a few frames.
    std::vector<EyeMatch> matches;
    size_t frames = 0;
    WallClock last_frame = WallClock::min();
    const WallClock match_start = current_time();
    while (frames < EYE_MATCH_FRAMES && seconds_from(match_start) < 5){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (!snapshot || snapshot.timestamp == last_frame){
            context.wait_until(current_time() + 20ms);
            continue;
        }
        last_frame = snapshot.timestamp;
        frames++;
        std::vector<EyeMatch> found;
        if (zoom != ScreenZoom::ZOOMED){
            found = locate_eyes(*snapshot.frame, EYE_SEARCH_REGION, eye_template, EYE_SCALES_UNZOOMED);
        }
        if (zoom != ScreenZoom::UNZOOMED){
            std::vector<EyeMatch> zoomed = locate_eyes(*snapshot.frame, EYE_SEARCH_REGION, eye_template, EYE_SCALES_ZOOMED);
            found.insert(found.end(), zoomed.begin(), zoomed.end());
            std::sort(found.begin(), found.end(), [](const EyeMatch& a, const EyeMatch& b){
                return a.score > b.score;
            });
        }
        if (!found.empty() && (matches.empty() || found[0].score > matches[0].score)){
            matches = std::move(found);
        }
        context.wait_until(current_time() + 150ms);
    }
    const double best_seen = matches.empty() ? 0 : matches[0].score;
    while (!matches.empty() && (matches.back().score < EYE_MATCH_MIN || matches.size() > EYE_MATCH_CANDIDATES)){
        matches.pop_back();
    }
    auto describe = [](const EyeMatch& m){
        return "eyes at X " + std::to_string(std::lround(m.left_x * 1920)) + " and "
            + std::to_string(std::lround(m.right_x * 1920)) + ", Y " + std::to_string(std::lround(m.y * 1080))
            + " (match " + tostr_fixed(m.score, 2) + ", scale " + tostr_fixed(m.scale, 2) + ")";
    };
    if (matches.empty()){
        ret.how = "no pair of eyes matched the " + template_name + " template (best "
            + tostr_fixed(best_seen, 2) + ", needs " + tostr_fixed(EYE_MATCH_MIN, 2) + ")";
        return ret;
    }
    for (const EyeMatch& m : matches){
        env.log("Eye template candidate: " + describe(m) + ".", COLOR_BLUE);
    }

    //  2. Confirm with a blink round the candidates.
    double rx0 = 1, ry0 = 1, rx1 = 0, ry1 = 0;
    for (const EyeMatch& m : matches){
        rx0 = std::min(rx0, m.left_x - m.box.width);
        rx1 = std::max(rx1, m.right_x + m.box.width);
        ry0 = std::min(ry0, m.y - m.box.height);
        ry1 = std::max(ry1, m.y + m.box.height);
    }
    rx0 = std::max(0.0, rx0);
    ry0 = std::max(0.0, ry0);
    rx1 = std::min(1.0, rx1);
    ry1 = std::min(1.0, ry1);
    ImageFloatBox watch(rx0, ry0, rx1 - rx0, ry1 - ry0);
    OverlayBoxScope watch_box(env.console.overlay(), COLOR_YELLOW, watch, "Waiting for a blink");
    say("Eye matched, waiting for a blink");

    std::unique_ptr<EyeBlinkSpotter> spotter;
    std::vector<uint8_t> luma;
    size_t frame_width = 0;
    size_t frame_height = 0;
    size_t x0 = 0;
    size_t y0 = 0;
    size_t region_width = 0;
    size_t region_height = 0;
    std::vector<size_t> blinks(matches.size(), 0);
    auto count_blinks = [&](){
        for (size_t c = 0; c < matches.size(); c++){
            const EyeMatch& m = matches[c];
            double cx = (m.left_x + m.right_x) / 2 * (double)frame_width - (double)x0;
            double cy = m.y * (double)frame_height - (double)y0;
            double radius = (m.right_x - m.left_x) / 2 * (double)frame_width + m.box.width * (double)frame_width / 2;
            blinks[c] = spotter->blinks_near(cx, cy, radius);
        }
        return blinks[0] > 0;
    };
    const WallClock start = current_time();
    last_frame = WallClock::min();
    while (seconds_from(start) < EYE_CONFIRM_SECONDS){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (!snapshot || snapshot.timestamp == last_frame){
            context.wait_until(current_time() + 10ms);
            continue;
        }
        last_frame = snapshot.timestamp;
        const ImageRGB32& image = *snapshot.frame;
        if (!spotter){
            frame_width = image.width();
            frame_height = image.height();
            x0 = (size_t)(watch.x * (double)frame_width);
            y0 = (size_t)(watch.y * (double)frame_height);
            region_width = std::min(frame_width - x0, (size_t)(watch.width * (double)frame_width));
            region_height = std::min(frame_height - y0, (size_t)(watch.height * (double)frame_height));
            size_t cell = std::max<size_t>(3, (size_t)std::llround(6.0 * (double)frame_height / 1080.0));
            spotter = std::make_unique<EyeBlinkSpotter>(region_width, region_height, cell);
            luma.resize(region_width * region_height);
        }else if (image.width() != frame_width || image.height() != frame_height){
            continue;
        }
        for (size_t y = 0; y < region_height; y++){
            uint8_t* row = luma.data() + y * region_width;
            for (size_t x = 0; x < region_width; x++){
                uint32_t pixel = image.pixel(x0 + x, y0 + y);
                uint32_t r = (pixel >> 16) & 0xff;
                uint32_t g = (pixel >> 8) & 0xff;
                uint32_t b = pixel & 0xff;
                row[x] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
            }
        }
        spotter->add_frame(std::chrono::duration<double>(snapshot.timestamp - start).count(), luma);
        if (count_blinks()){
            break;
        }
    }
    double seconds = seconds_from(start);

    //  3. A blinking candidate wins (best match first); else a sure match alone.
    size_t chosen = matches.size();
    for (size_t c = 0; c < matches.size(); c++){
        if (blinks[c] > 0){
            chosen = c;
            break;
        }
    }
    if (chosen < matches.size()){
        ret.how = describe(matches[chosen]) + ", confirmed by a blink after " + tostr_fixed(seconds, 0) + " s";
    }else if (matches[0].score >= EYE_MATCH_SURE){
        chosen = 0;
        ret.how = describe(matches[0]) + ", no blink seen in " + tostr_fixed(seconds, 0) + " s but the match is strong";
    }else{
        ret.how = "the best eye match (" + describe(matches[0]) + ") is weak and did not blink in "
            + tostr_fixed(seconds, 0) + " s";
        return ret;
    }
    ret.found = true;
    ret.box = matches[chosen].box;
    ret.score = matches[chosen].score;
    return ret;
}

}   //  namespace EyeLocator



//  The + wheel of registered items: four slots round the stick icon. A coarse
//  6x6 colour grid of the Explorer Kit's icon, from the Mysterious Shard
//  Farmer (taken from the author's screenshot of the wheel).
static const int SEED_KIT_GRID[36][3] = {
    {255,255,255},{255,255,255},{255,255,255},{255,255,255},{255,255,255},{255,255,255},
    {255,255,255},{237,236,232},{169,167,152},{240,240,239},{245,245,244},{255,255,255},
    {255,255,255},{205,206,199},{135,146,130},{164,150,91},{151,146,110},{255,255,255},
    {255,255,255},{224,225,224},{224,231,229},{168,187,187},{143,163,160},{255,255,255},
    {255,255,255},{181,172,157},{155,150,128},{154,126,102},{185,194,193},{255,255,255},
    {255,255,255},{255,255,255},{255,255,254},{255,255,255},{255,255,255},{255,255,255},
};

//  With the + wheel open (unzoomed): the stick direction of the Explorer Kit's
//  slot. Left if it cannot be told, where it usually is.
static JoystickPosition seed_explorer_kit_slot(SingleSwitchProgramEnvironment& env, const VideoSnapshot& wheel){
    struct Slot{ const char* name; double x; double y; JoystickPosition dir; };
    const Slot SLOTS[4] = {
        {"up",    0.4997, 0.1642, {0, +1}},
        {"left",  0.3593, 0.4129, {-1, 0}},
        {"right", 0.6407, 0.4129, {+1, 0}},
        {"down",  0.4997, 0.6617, {0, -1}},
    };
    const double HALF_W = 0.0474;
    const double HALF_H = 0.0846;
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
        ImageFloatBox box(slot.x - HALF_W, slot.y - HALF_H, 2 * HALF_W, 2 * HALF_H);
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
                const int* want = SEED_KIT_GRID[gy * 6 + gx];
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
    if (best > 14 || second - best < 8){
        env.log("Couldn't tell which slot holds the Explorer Kit (best " + tostr_fixed(best, 1)
            + ", next " + tostr_fixed(second, 1) + "). Picking the left slot.", COLOR_ORANGE);
        return FALLBACK;
    }
    env.log(std::string("Explorer Kit is in the ") + SLOTS[best_index].name + " slot ("
        + tostr_fixed(best, 1) + " against " + tostr_fixed(second, 1) + ").");
    return SLOTS[best_index].dir;
}

//  Unzoomed: + opens the wheel, the stick picks the Explorer Kit wherever it
//  is, and its "There's a time and place" box keeps the player from fidgeting.
static void use_explorer_kit(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    pbf_press_button(context, BUTTON_PLUS, 80ms, 900ms);
    context.wait_for_all_requests();
    VideoSnapshot wheel = env.console.video().snapshot();
    JoystickPosition toward = seed_explorer_kit_slot(env, wheel);
    pbf_move_left_joystick(context, toward, 300ms, 1200ms);
    context.wait_for_all_requests();
}

//  Whether a dialogue box (such as "There's a time and place...") is on the
//  unzoomed screen: most of 5 frames.
static bool dialog_box_showing(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    ShortDialogDetector detector;
    VideoOverlaySet overlays(env.console.overlay());
    detector.make_overlays(overlays);
    size_t seen = 0;
    size_t frames = 0;
    for (size_t c = 0; c < 5; c++){
        VideoSnapshot snapshot = env.console.video().snapshot();
        if (snapshot){
            frames++;
            if (detector.detect(*snapshot.frame)){
                seen++;
            }
        }
        context.wait_for(std::chrono::milliseconds(150));
    }
    env.log("Dialogue box seen in " + std::to_string(seen) + " of " + std::to_string(frames) + " frames.");
    return frames > 0 && seen * 2 > frames;
}



BlinkSeedFinder_Descriptor::BlinkSeedFinder_Descriptor()
    : SingleSwitchProgramDescriptor(
        "PokemonBDSP:BlinkSeedFinder",
        STRING_POKEMON + " BDSP", "Blink Seed Finder",
        "",
        "Find the RNG seed from the player's blinks anywhere the player faces the camera "
        "and nothing else on screen blinks, and log the PokeFinder seeds. "
        "Before starting, set Auto-Sleep to Never in the Switch's System Settings "
        "(Sleep Mode): the program presses nothing to keep the Switch awake.",
        PanelQualityStanding::OFFICIAL_BETA,
        ProgramControllerClass::StandardController_NoRestrictions,
        FeedbackType::REQUIRED,
        AllowCommandsWhenRunning::ENABLE_COMMANDS
    )
{}


BlinkSeedFinder::BlinkSeedFinder(GameConsole::ConsoleSystemSession& system)
    : m_system(system)
    , ROUTE_CHOICE(
        "<b>Go to the Seed Spot First:</b><br>Ramanas Park cave: from the overworld, open "
        "the map (X, then +), fly to Ramanas Park, walk into a cave and turn to face the "
        "camera, then watch the eye there. If the game will not fly (you are already in the "
        "park), the program stops and asks you to move to a spot you can fly from. Nothing: "
        "watch where you stand. Custom: the route below.",
        seed_finder_route_database(),
        LockMode::LOCK_WHILE_RUNNING,
        RouteChoice::RAMANAS_CAVE
    )
    , ROUTE(
        false,
        std::string("<b>Custom Route:</b><br>Only with Custom above. Ends still and facing "
        "the camera with the eye in the Eye Box. ") + RNG_SCRIPT_HELP,
        LockMode::LOCK_WHILE_RUNNING,
        "", "X WAIT:1500 PLUS WAIT:2500 ... WALK_UP:3000 WAIT:3000 DOWN"
    )
    , ROUTE_GAP_MS(
        "<b>Custom Route: Time After Each Press (ms):</b><br>The built-in route always "
        "uses 400.",
        LockMode::LOCK_WHILE_RUNNING,
        400, 100, 10000
    )
    , EYE_X(
        "<b>Eye Box X (px):</b><br>Left edge of the box around the player's eye, in pixels "
        "of a 1920x1080 picture (on a 1280x720 capture, multiply by 1.5). Shows in red on "
        "the video. Not used with the Ramanas Park cave route, which always watches X 945, "
        "Y 535, 55x55 (zoomed in at the end of the route).",
        LockMode::LOCK_WHILE_RUNNING,
        904, 0, 1919
    )
    , EYE_Y(
        "<b>Eye Box Y (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        486, 0, 1079
    )
    , EYE_WIDTH(
        "<b>Eye Box Width (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        41, 4, 400
    )
    , EYE_HEIGHT(
        "<b>Eye Box Height (px):</b>",
        LockMode::LOCK_WHILE_RUNNING,
        53, 4, 400
    )
    , EYE_SOURCE(
        "<b>Eye Image:</b><br>Capturing it fits whatever lighting the spot has. The stock "
        "image only fits the bedroom.",
        seed_finder_eye_source_database(),
        LockMode::LOCK_WHILE_RUNNING,
        EyeSource::CAPTURE
    )
    , GO_HOME_WHEN_DONE(false)
{
    PA_ADD_OPTION(ROUTE_CHOICE);
    PA_ADD_OPTION(ROUTE);
    PA_ADD_OPTION(ROUTE_GAP_MS);
    PA_ADD_OPTION(PLAYER_MODEL);
    PA_ADD_OPTION(EYE_X);
    PA_ADD_OPTION(EYE_Y);
    PA_ADD_OPTION(EYE_WIDTH);
    PA_ADD_OPTION(EYE_HEIGHT);
    PA_ADD_OPTION(EYE_SOURCE);
    PA_ADD_OPTION(COLLECTION_DISPLAY);
    PA_ADD_OPTION(STATE_DISPLAY);
    PA_ADD_OPTION(GO_HOME_WHEN_DONE);

    EYE_X.add_listener(*this);
    EYE_Y.add_listener(*this);
    EYE_WIDTH.add_listener(*this);
    EYE_HEIGHT.add_listener(*this);
    ROUTE_CHOICE.add_listener(*this);
    update_eye_preview();
}
BlinkSeedFinder::~BlinkSeedFinder(){
    ROUTE_CHOICE.remove_listener(*this);
    EYE_HEIGHT.remove_listener(*this);
    EYE_WIDTH.remove_listener(*this);
    EYE_Y.remove_listener(*this);
    EYE_X.remove_listener(*this);
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
}
ImageFloatBox BlinkSeedFinder::eye_box() const{
    if ((RouteChoice)ROUTE_CHOICE == RouteChoice::RAMANAS_CAVE){
        return ImageFloatBox(945.0 / 1920.0, 535.0 / 1080.0, 55.0 / 1920.0, 55.0 / 1080.0);
    }
    return ImageFloatBox(
        (double)(uint16_t)EYE_X / 1920.0, (double)(uint16_t)EYE_Y / 1080.0,
        (double)(uint16_t)EYE_WIDTH / 1920.0, (double)(uint16_t)EYE_HEIGHT / 1080.0
    );
}
void BlinkSeedFinder::update_eye_preview(){
    LockGuard<Mutex> lg(m_preview_lock);
    m_eye_preview.reset();
    m_eye_preview = std::make_unique<OverlayBoxScope>(m_system.overlay(), COLOR_RED, eye_box(), "Eye Box");
}
void BlinkSeedFinder::on_config_value_changed(void*){
    update_eye_preview();
}


void BlinkSeedFinder::program(SingleSwitchProgramEnvironment& env, ProControllerContext& context){
    STATE_DISPLAY.reset();
    COLLECTION_DISPLAY.reset();
    SeedFinderOverlay ui(env.console.overlay());

    Script route;
    switch ((RouteChoice)ROUTE_CHOICE){
    case RouteChoice::RAMANAS_CAVE:
        ui.phase.set_text("Flying to Ramanas Park", COLOR_ORANGE);
        go_to_ramanas_cave(env, context, [&ui](const std::string& step){
            ui.detail.set_text(step);
        });
        break;

    case RouteChoice::CUSTOM:
        route = parse_script(
            env.logger(), "Custom Route", ROUTE, Milliseconds((uint16_t)ROUTE_GAP_MS)
        );
        break;
    default:
        break;
    }
    if (!route.steps.empty()){
        ui.phase.set_text("Walking the custom route", COLOR_ORANGE);
        ui.detail.set_text(std::to_string(route.steps.size()) + " steps");
        run_script(env, context, "Route to the seed spot", route);
        context.wait_for(std::chrono::seconds(1));
    }

    //  Find the eye on screen; the Eye Box setting (or the Ramanas Park one) is
    //  the fallback when the match is weak.
    ImageFloatBox box = eye_box();
    std::unique_ptr<OverlayBoxScope> found_box;
    {
        ui.phase.set_text("Finding the eye", COLOR_ORANGE);
        ui.detail.set_text("Checking the Switch zoom. Keep still.");
        EyeLocator::ScreenZoom zoom = EyeLocator::detect_screen_zoom(env, context);

        //  The player only stays still with the "There's a time and place"
        //  box up (from + then Left). The Ramanas Park route already did that;
        //  otherwise check for the box, unzoomed, and press + then Left if it
        //  is missing.
        if ((RouteChoice)ROUTE_CHOICE != RouteChoice::RAMANAS_CAVE){
            const bool zoomed = zoom == EyeLocator::ScreenZoom::ZOOMED;
            if (zoomed){
                pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
                pbf_press_button(context, BUTTON_HOME, 50ms, 1500ms);
                context.wait_for_all_requests();
            }
            ui.detail.set_text("Checking for the \"time and place\" box");
            if (dialog_box_showing(env, context)){
                env.log("The \"time and place\" box is up, so the player will not fidget.");
            }else{
                env.log("No \"time and place\" box: using the Explorer Kit so the player stops fidgeting.");
                ui.detail.set_text("Using the Explorer Kit (+) to stop the fidgeting");
                use_explorer_kit(env, context);
                if (!dialog_box_showing(env, context)){
                    env.log("Still no \"time and place\" box after the Explorer Kit. Going on; the "
                        "player may fidget.", COLOR_ORANGE);
                }
            }
            if (zoomed){
                pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
                pbf_press_button(context, BUTTON_HOME, 50ms, 2000ms);
                context.wait_for_all_requests();
            }
        }
        EyeLocator::EyeFound eye = EyeLocator::find_player_eye(
            env, context, PLAYER_MODEL.model_number(), zoom,
            [&ui](const std::string& step){
                ui.detail.set_text(step + ". Keep still.");
            }
        );
        if (eye.found){
            box = eye.box;
            env.log("Found the eye: " + eye.how + ". Eye Box at X " + std::to_string(std::lround(box.x * 1920))
                + ", Y " + std::to_string(std::lround(box.y * 1080)) + ", "
                + std::to_string(std::lround(box.width * 1920)) + "x" + std::to_string(std::lround(box.height * 1080))
                + " px.", COLOR_BLUE);
            found_box = std::make_unique<OverlayBoxScope>(env.console.overlay(), COLOR_GREEN, box, "Eye found");
            //  The red Eye Box from the settings is not used now: hide it so
            //  only the box being watched shows. Back when a setting changes.
            {
                LockGuard<Mutex> lg(m_preview_lock);
                m_eye_preview.reset();
            }
            ui.phase.set_text("Eye found (match " + tostr_fixed(eye.score, 2) + ")", COLOR_GREEN);
        }else{
            env.log("EYE NOT FOUND: " + eye.how + ". Using the Eye Box from the settings. Check the red "
                "box is on your eye.", COLOR_ORANGE);
            ui.phase.set_text("EYE NOT FOUND: using the Eye Box setting", COLOR_ORANGE);
        }
        context.wait_for(std::chrono::seconds(1));
    }

    ui.phase.set_text("Finding the seed from blinks", COLOR_GREEN);
    ui.detail.set_text("Keep still. First 3 min learn the blink");
    ui.blinks.set_mirror(&COLLECTION_DISPLAY.progress);
    ui.elapsed.set_elapsed("Watching for ", current_time());

    BlinkRecoveryConfig config;
    config.npcs = 1;
    //  No keep-awake press: nothing is sent while the blinks are watched. The
    //  interval is set past any run so the watcher's default right-stick
    //  flick never fires either.
    config.keep_awake_interval = std::chrono::seconds(24 * 3600);
    BlinkRecovery recovery = find_seed_from_eye(
        env, context, box, PLAYER_MODEL.model_number(),
        EYE_SOURCE == EyeSource::CAPTURE, config, COLLECTION_DISPLAY,
        [&ui](const std::string& step){
            ui.detail.set_text(step + ". Keep still.");
        }
    );
    if (!recovery.success){
        ui.phase.set_text("Gave up finding the seed", COLOR_RED);
        throw UserSetupError(env.logger(),
            "Gave up: " + recovery.failure_reason + ". Check the overlay box is on the "
            "player's eye, that the player faces the camera, and that nothing else on screen "
            "blinks."
        );
    }
    STATE_DISPLAY.set_state(recovery.state, recovery.clock.advance_at(current_time()));
    STATE_DISPLAY.set_confidence_unique();
    {
        uint64_t seed0 = 0;
        uint64_t seed1 = 0;
        xorshift128_state_to_seed_pair(recovery.state, seed0, seed1);
        ui.seed.set_text("Seed 0: " + tostr_hex_padded(16, seed0), COLOR_GREEN);
        ui.seed_more.set_text("Seed 1: " + tostr_hex_padded(16, seed1), COLOR_GREEN);
        ui.blinks.set_text("Blinks: done (" + std::to_string(recovery.events) + " rolls)", COLOR_CYAN);
        ui.elapsed.set_text("Advance " + std::to_string(recovery.clock.advance_at(current_time())));
        ui.phase.set_text("Seed found", COLOR_GREEN);
        ui.detail.set_text("Seeds are in the log too");
    }
    if ((RouteChoice)ROUTE_CHOICE == RouteChoice::RAMANAS_CAVE){
        ui.detail.set_text("Zoom off, clearing the + box");
        //  Undo the route's zoom (double Home), then clear the dialogue the
        //  + press left on screen.
        pbf_press_button(context, BUTTON_HOME, 50ms, 100ms);
        pbf_press_button(context, BUTTON_HOME, 50ms, 1500ms);
        pbf_press_button(context, BUTTON_A, 80ms, 800ms);
        pbf_press_button(context, BUTTON_A, 80ms, 800ms);
        context.wait_for_all_requests();
        env.log("Turned the zoom off (Home twice) and cleared the dialogue (A twice).");
    }
    env.log("Put these seeds under Known Seeds in the Fossil Revival RNG or the Static "
        "Encounter RNG.", COLOR_BLUE);

    ui.phase.set_text("Done", COLOR_GREEN);
    update_eye_preview();
    GO_HOME_WHEN_DONE.run_end_of_program(context);
}



}
}
}
